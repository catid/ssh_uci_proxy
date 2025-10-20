#include <libssh/libssh.h>
#include <nlohmann/json.hpp>

#include <windows.h>
#include <io.h>
#include <fcntl.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "io_utils.hpp"

using json = nlohmann::json;
namespace fs = std::filesystem;

// ---------------- Debug helpers ----------------
static fs::path g_exe_dir;
static bool     g_debug_boxes = false;
static fs::path g_log_path;

static std::wstring utf8_to_w(const std::string& s) {
    if (s.empty()) return L"";
    int needed = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) return L"(utf8 error)";
    std::wstring w(needed, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), needed);
    return w;
}

static void dbg_log(const std::string& msg) {
    try {
        std::ofstream f(g_log_path, std::ios::app | std::ios::binary);
        f << msg << "\r\n";
    } catch (...) {
        // ignore logging failures
    }
}

static void dbg_box(const std::string& msg, const std::string& title = "lc0_ssh_bridge") {
    dbg_log("MSGBOX: " + msg);
    if (!g_debug_boxes) return;
    std::wstring wmsg = utf8_to_w(msg);
    std::wstring wttl = utf8_to_w(title);
    MessageBoxW(nullptr, wmsg.c_str(), wttl.c_str(),
                MB_OK | MB_ICONINFORMATION | MB_TOPMOST | MB_SETFOREGROUND);
}

static void dbg_err(const std::string& msg) {
    dbg_log("ERROR: " + msg);
    if (!g_debug_boxes) return;
    std::wstring wmsg = utf8_to_w(msg);
    MessageBoxW(nullptr, wmsg.c_str(), L"lc0_ssh_bridge ERROR",
                MB_OK | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
}

// ---------------- Path helpers ----------------
static fs::path exe_dir() {
    try {
        wchar_t buf[MAX_PATH]{};
        DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
        if (n == 0 || n >= MAX_PATH) return fs::current_path();
        return fs::path(buf).parent_path();
    } catch (...) {
        return fs::current_path();
    }
}

static std::string ssh_err(ssh_session s) {
    const char* e = ssh_get_error(s);
    return e ? std::string(e) : std::string("(no ssh error)");
}

static int ensure_known_host(ssh_session sess, bool strict) {
    int state = ssh_is_server_known(sess);
    switch (state) {
        case SSH_SERVER_KNOWN_OK: return SSH_OK;
        case SSH_SERVER_KNOWN_CHANGED:
        case SSH_SERVER_FOUND_OTHER:
        case SSH_SERVER_ERROR: return SSH_ERROR;
        case SSH_SERVER_FILE_NOT_FOUND:
        case SSH_SERVER_NOT_KNOWN:
            if (strict) return SSH_ERROR;
            return ssh_write_knownhost(sess);
    }
    return SSH_ERROR;
}

static bool load_config(json& cfg, std::string& used_path) {
    try {
        if (const char* env = std::getenv("LC0_SSH_BRIDGE_CONFIG")) {
            std::ifstream f(env);
            if (f) {
                f >> cfg;
                used_path = env;
                return true;
            }
        }
        fs::path p = g_exe_dir / "lc0_ssh_bridge.json";
        std::ifstream f(p);
        if (f) {
            f >> cfg;
            used_path = p.string();
            return true;
        }
    } catch (const std::exception& e) {
        dbg_log(std::string("load_config: exception: ") + e.what());
    }
    used_path.clear();
    return false;
}

static void apply_defaults(json& cfg) {
    const json defaults = {
        {"host", "ripper2.lan"},
        {"user", "catid"},
        {"port", 22},
        {"keyfile", ""},
        {"known_hosts", ""},
        {"strict_hostkey_checking", true},
        {"server_alive_interval_sec", 30},
        {"remote_cmd", "/home/catid/sources/lc0/build/release/lc0 --backend=cuda-fp16 --weights=/home/catid/sources/lc0/weights/BT4-1024x15x32h-swa-6147500.pb.gz -t 128"},
        {"stderr_to_stdout", false},
        {"debug_message_boxes", false}
    };
    for (auto& [k, v] : defaults.items()) {
        if (!cfg.contains(k)) cfg[k] = v;
    }
}

int main() {
    g_exe_dir = exe_dir();
    g_log_path = g_exe_dir / "lc0_ssh_bridge_debug.log";
    {
        std::ofstream wipe(g_log_path, std::ios::trunc | std::ios::binary);
        wipe << "lc0_ssh_bridge start\n";
    }
    dbg_log("EXE DIR = " + g_exe_dir.string());

    json cfg;
    std::string cfg_path;
    load_config(cfg, cfg_path);
    apply_defaults(cfg);

    g_debug_boxes = cfg.value("debug_message_boxes", false);
    dbg_box("Config path: " + (cfg_path.empty() ? std::string("(defaults)") : cfg_path) +
            "\nLog: " + g_log_path.string(),
            "Startup");

    const std::string host   = cfg["host"];
    const std::string user   = cfg["user"];
    const int         port   = cfg["port"];
    const std::string keyfile= cfg["keyfile"];
    const std::string kh     = cfg["known_hosts"];
    const bool        strict = cfg["strict_hostkey_checking"];
    const std::string cmd    = cfg["remote_cmd"];
    const bool        merge_err = cfg["stderr_to_stdout"];

    if (user.empty() || cmd.empty()) {
        dbg_err("Config error: missing 'user' or 'remote_cmd'");
        return 2;
    }

    dbg_box("Connecting...\n" +
            std::string("host=") + host + " port=" + std::to_string(port) + "\nuser=" + user +
            "\nkeyfile=" + (keyfile.empty() ? "(auto)" : keyfile) +
            "\nknown_hosts=" + (kh.empty() ? "(default)" : kh),
            "SSH connect");

    ssh_session sess = ssh_new();
    if (!sess) {
        dbg_err("ssh_new failed");
        return 3;
    }

    ssh_options_set(sess, SSH_OPTIONS_HOST, host.c_str());
    ssh_options_set(sess, SSH_OPTIONS_PORT, &port);
    ssh_options_set(sess, SSH_OPTIONS_USER, user.c_str());
    if (!kh.empty()) ssh_options_set(sess, SSH_OPTIONS_KNOWNHOSTS, kh.c_str());

    int verb = SSH_LOG_NOLOG;
    ssh_options_set(sess, SSH_OPTIONS_LOG_VERBOSITY, &verb);

    if (ssh_connect(sess) != SSH_OK) {
        dbg_err(std::string("ssh_connect failed: ") + ssh_err(sess));
        ssh_free(sess);
        return 4;
    }
    dbg_box("ssh_connect OK", "SSH");

    if (ensure_known_host(sess, strict) != SSH_OK) {
        dbg_err("Host key check failed (strict_hostkey_checking=true).");
        ssh_disconnect(sess);
        ssh_free(sess);
        return 5;
    }
    dbg_box("Known-host OK", "SSH");

    if (ssh_userauth_publickey_auto(sess,
                                    nullptr,
                                    keyfile.empty() ? nullptr : keyfile.c_str()) != SSH_AUTH_SUCCESS) {
        dbg_err(std::string("Auth failed: ") + ssh_err(sess));
        ssh_disconnect(sess);
        ssh_free(sess);
        return 6;
    }
    dbg_box("Auth OK (publickey)", "SSH");

    ssh_channel ch = ssh_channel_new(sess);
    if (!ch) {
        dbg_err("ssh_channel_new failed");
        ssh_disconnect(sess);
        ssh_free(sess);
        return 7;
    }
    if (ssh_channel_open_session(ch) != SSH_OK) {
        dbg_err(std::string("open_session failed: ") + ssh_err(sess));
        ssh_channel_free(ch);
        ssh_disconnect(sess);
        ssh_free(sess);
        return 8;
    }

    if (ssh_channel_request_exec(ch, cmd.c_str()) != SSH_OK) {
        dbg_err(std::string("exec failed: ") + ssh_err(sess) + "\ncmd=" + cmd);
        ssh_channel_close(ch);
        ssh_channel_free(ch);
        ssh_disconnect(sess);
        ssh_free(sess);
        return 9;
    }
    dbg_box("Remote exec OK", "Bridge");

    std::atomic<bool> done{false};
    std::mutex out_mu;

    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);

    int stdin_fd = _fileno(stdin);

    std::thread t_in([&]() {
        dbg_log("t_in: start");
        std::vector<unsigned char> raw(4096);
        std::vector<unsigned char> norm;
        bool pending_cr = false;

        while (!done.load()) {
            int r = _read(stdin_fd, raw.data(), static_cast<unsigned int>(raw.size()));
            if (r > 0) {
                bridge::io::normalize_crlf(raw.data(), static_cast<std::size_t>(r), norm, pending_cr);
                dbg_log("t_in: read bytes=" + std::to_string(r) +
                        " normalized=" + std::to_string(norm.size()));

                if (!norm.empty()) {
                    dbg_log("t_in: data=\"" + bridge::io::escape(norm.data(), norm.size()) + "\"");
                    std::size_t offset = 0;
                    while (offset < norm.size()) {
                        int w = ssh_channel_write(ch,
                                                  reinterpret_cast<const char*>(norm.data() + offset),
                                                  static_cast<uint32_t>(norm.size() - offset));
                        if (w == SSH_ERROR) {
                            dbg_log("t_in: ssh_channel_write ERROR");
                            done.store(true);
                            return;
                        }
                        if (w == 0) {
                            dbg_log("t_in: ssh_channel_write returned 0, retry");
                            std::this_thread::sleep_for(std::chrono::milliseconds(1));
                            continue;
                        }
                        dbg_log("t_in: ssh_channel_write wrote " + std::to_string(w));
                        offset += static_cast<std::size_t>(w);
                    }
                }
            } else if (r == 0) {
                dbg_log("t_in: stdin EOF");
                std::vector<unsigned char> tail;
                if (bridge::io::flush_pending_cr(tail, pending_cr)) {
                    dbg_log("t_in: flushing pending CR on EOF");
                    ssh_channel_write(ch,
                                      reinterpret_cast<const char*>(tail.data()),
                                      static_cast<uint32_t>(tail.size()));
                }
                ssh_channel_send_eof(ch);
                break;
            } else {
                if (errno == EINTR) continue;
                dbg_log("t_in: _read error=" + std::to_string(errno));
                break;
            }
        }
        dbg_log("t_in: exit");
    });

    auto pump_stream = [&](int stream_id, const char* name) {
        dbg_log(std::string(name) + ": start");
        std::vector<char> buf(8192);
        char last = '\0';

        while (!done.load()) {
            int r = ssh_channel_read_timeout(ch,
                                             buf.data(),
                                             static_cast<uint32_t>(buf.size()),
                                             stream_id,
                                             200);
            if (r == SSH_ERROR) {
                dbg_log(std::string(name) + ": read ERROR");
                done.store(true);
                break;
            }
            if (r == SSH_EOF) {
                dbg_log(std::string(name) + ": SSH_EOF");
                break;
            }
            if (r == SSH_AGAIN) {
                continue;
            }
            if (r > 0) {
                dbg_log(std::string(name) + ": bytes=" + std::to_string(r) +
                        " data=\"" +
                        bridge::io::escape(reinterpret_cast<unsigned char*>(buf.data()),
                                           static_cast<std::size_t>(r)) + "\"");
                std::lock_guard<std::mutex> lock(out_mu);
                for (int i = 0; i < r; ++i) {
                    char c = buf[i];
                    if (c == '\n' && last != '\r') {
                        std::fputc('\r', stdout);
                    }
                    std::fputc(c, stdout);
                    last = c;
                }
                std::fflush(stdout);
            }
            if (ssh_channel_is_eof(ch)) break;
        }
        dbg_log(std::string(name) + ": exit");
    };

    std::thread t_out([&]() { pump_stream(0, "stdout"); });
    std::thread t_err;
    if (merge_err) {
        t_err = std::thread([&]() { pump_stream(1, "stderr"); });
    }

    dbg_box("Bridge running. Waiting for remote EOF...", "Bridge");

    while (!ssh_channel_is_eof(ch)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    done.store(true);

#ifdef _WIN32
    CancelSynchronousIo(reinterpret_cast<HANDLE>(t_in.native_handle()));
#endif

    if (t_err.joinable()) t_err.join();
    t_out.join();
    t_in.join();

    int status = ssh_channel_get_exit_status(ch);
    dbg_box("Remote exit status = " + std::to_string(status), "Bridge");

    ssh_channel_close(ch);
    ssh_channel_free(ch);
    ssh_disconnect(sess);
    ssh_free(sess);

    dbg_box("Bridge exit " + std::to_string(status), "Bridge");
    return status;
}
