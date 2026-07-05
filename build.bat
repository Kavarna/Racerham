call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"

rmdir bin

cd build
meson compile -C meson-src
meson install -C meson-src
cd ..
copy /Y build\meson-src\compile_commands.json .
