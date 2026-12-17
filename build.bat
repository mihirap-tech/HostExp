@echo off
REM Builds the HostExp web server on Windows (g++ with libpq). Run from the HostExp folder:   .\build.bat
REM Set PG_DIR if PostgreSQL is installed in a non-default location, e.g.:
REM   set PG_DIR=C:\Program Files\PostgreSQL\17

setlocal enabledelayedexpansion

if not defined PG_DIR (
    for %%V in (17 16 15 14) do (
        if exist "C:\Program Files\PostgreSQL\%%V\include\libpq-fe.h" (
            set "PG_DIR=C:\Program Files\PostgreSQL\%%V"
            goto :found_pg
        )
    )
)

:found_pg
if not exist "%PG_DIR%\include\libpq-fe.h" (
    echo ERROR: PostgreSQL libpq headers ^(libpq-fe.h^) not found.
    echo Install PostgreSQL or libpq, or set PG_DIR to your PostgreSQL installation directory,
    echo or configure with CMake ^(recommended^):
    echo   cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=...
    exit /b 1
)

set FILES=
for /r src %%f in (*.cpp) do call set FILES=%%FILES%% "%%f"

echo Compiling HostExp with PostgreSQL libpq...
g++ -std=c++17 -O2 -Wall -D_WIN32_WINNT=0x0A00 -Iinclude -Ithird_party -I"%PG_DIR%\include" %FILES% -L"%PG_DIR%\lib" -lpq -lws2_32 -o hostexp.exe
if errorlevel 1 (
    echo BUILD FAILED
    exit /b 1
)
echo Build OK - ensure "%PG_DIR%\bin" or libpq.dll is on PATH, set DATABASE_URL, then run: .\run.bat
