@echo off
REM Optional: builds the old text-menu version (console_main.cpp) as hostexp_console.exe
REM Requires PG_DIR or PostgreSQL installed under C:\Program Files\PostgreSQL\<version>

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
    echo ERROR: libpq-fe.h not found. Set PG_DIR to your PostgreSQL directory.
    exit /b 1
)

set FILES=
for /r src %%f in (*.cpp) do (
    echo %%f | findstr /i /c:"\\server\\" /c:"\\src\\main.cpp" >nul || call set FILES=%%FILES%% "%%f"
)
g++ -std=c++17 -O2 -Iinclude -I"%PG_DIR%\include" extras\console_main.cpp %FILES% -L"%PG_DIR%\lib" -lpq -o hostexp_console.exe
