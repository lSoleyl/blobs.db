@echo off

SET SCRIPT_DIR=%~dp0
SET DIST_DIR=%SCRIPT_DIR%blobs.db-msvcp140
SET OUT_DIR=%SCRIPT_DIR%..\Out

REM cleanup from previous run
RMDIR /S /Q "%DIST_DIR%"
RM blobs.db-msvcp140.zip

REM prepare folder structure
MKDIR "%DIST_DIR%"
MKDIR "%DIST_DIR%\x64-Debug"
MKDIR "%DIST_DIR%\x64-Release"

SET INCLUDE_DIR=%OUT_DIR%\x64-Debug\include
IF NOT EXIST "%INCLUDE_DIR%" (
  ECHO "Include directory not found at: %INCLUDE_DIR%!"
  EXIT /B 1
)

IF NOT EXIST "%OUT_DIR%\x64-Release" (
  ECHO "Release build directory not found at: %OUT_DIR%\x64-Release"
  EXIT /B 1
)

XCOPY "%INCLUDE_DIR%\" "%DIST_DIR%\include\" /S

ROBOCOPY "%OUT_DIR%\x64-Debug" "%DIST_DIR%\x64-Debug" blobs.db.dll blobs.db.lib blobs.db.pdb blobs.sa.db.dll blobs.sa.db.lib blobs.sa.db.pdb blobsdb_server.exe blobsdb_server.pdb
ROBOCOPY "%OUT_DIR%\x64-Release" "%DIST_DIR%\x64-Release" blobs.db.dll blobs.db.lib blobs.db.pdb blobs.sa.db.dll blobs.sa.db.lib blobs.sa.db.pdb blobsdb_server.exe blobsdb_server.pdb

PUSHD "%DIST_DIR%"
7z a -sdel ..\blobs.db-msvcp140.zip *
POPD
RMDIR /S /Q "%DIST_DIR%"
