# Chessbase UCI Proxy

Using this to let me remotely access lc0 on my Linux server with 4 GPUs and 128 hyperthreads.  It uses SSH to access the server and run lc0, so nothing needs to run on the server side.


## How-to

Modify the json file to reference the location of your lc0 binary/model file and GPU setup.

I installed Chessbase on my Macbook using Parallels.

How to build this in a MacOS Parallels powershell:

```bash
PS C:\Users\catid\Desktop\ssh_bridge> cmake -B build-arm64 -S . -G "Visual Studio 17 2022" -A ARM64 `
>>   -DCMAKE_TOOLCHAIN_FILE="C:/vcpkg/scripts/buildsystems/vcpkg.cmake" `
>>   -DVCPKG_TARGET_TRIPLET=arm64-windows -DVCPKG_HOST_TRIPLET=arm64-windows
-- The CXX compiler identification is MSVC 19.44.35217.0
-- Detecting CXX compiler ABI info
-- Detecting CXX compiler ABI info - done
-- Check for working CXX compiler: C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/VC/Tools/MSVC/14.44.35207/bin/Hostarm64/arm64/cl.exe - skipped
-- Detecting CXX compile features
-- Detecting CXX compile features - done
-- Found OpenSSL: optimized;C:/vcpkg/installed/arm64-windows/lib/libcrypto.lib;debug;C:/vcpkg/installed/arm64-windows/debug/lib/libcrypto.lib (found version "3.6.0")
-- Found nlohmann_json: C:/vcpkg/installed/arm64-windows/share/nlohmann_json/nlohmann_jsonConfig.cmake (found version "3.12.0")
-- Configuring done (3.2s)
-- Generating done (0.0s)
-- Build files have been written to: C:/Users/catid/Desktop/ssh_bridge/build-arm64

cd build-arm64

cmake --build . --config Release
```

Then placed the .json file next to the executable and referenced it from Chessbase UCI Engine (select .exe dialog).

If it shows the author/name after a few seconds, it's working.
