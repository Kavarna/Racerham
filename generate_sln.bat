@echo off
setlocal enabledelayedexpansion

REM Should merge this into build.bat / clean_build.bat 


call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"

:: Default build type
set BUILD_TYPE=%1
if "%BUILD_TYPE%"=="" set BUILD_TYPE=debug

:: Optional second argument: sln
set GENERATE_SOLUTION=%2

:: Validate build type
if /I not "%BUILD_TYPE%"=="debug" if /I not "%BUILD_TYPE%"=="release" (
    echo Invalid argument. Use 'debug' or 'release'. Defaulting to 'debug'.
    set BUILD_TYPE=debug
)

:: Convert to Conan format (Debug/Release)
for /f %%A in ('powershell -Command "[CultureInfo]::CurrentCulture.TextInfo.ToTitleCase('%BUILD_TYPE%')"') do set BUILD_TYPE_CONAN=%%A

:: Ensure build directory exists
if not exist build mkdir build
cd build

:: Conan install
conan install .. --output-folder=. --build=missing --settings=build_type=%BUILD_TYPE_CONAN%

:: -----------------------------
:: SLN GENERATION MODE
:: -----------------------------
if /I "%GENERATE_SOLUTION%"=="sln" (
    echo Generating Visual Studio solution...

    if exist meson-vs rd /s /q meson-vs

    meson setup meson-vs .. --backend vs --buildtype %BUILD_TYPE% --native-file conan_meson_native.ini 

    echo Opening solution...
    for %%f in (meson-vs\*.sln) do start "" "%%f"

    cd ..
    endlocal
    exit /b
)


cd ..
copy /Y build\meson-src\compile_commands.json .

endlocal
