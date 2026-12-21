set PATH=%PATH%;c:\users\ci\bin_v2.20.x;c:\users\ci\workspace\libdcp\bin;c:\users\ci\workspace\libdcp\lib
xcopy ..\libdcp\tags build\tags\
xcopy ..\libdcp\ratings build\
set /p PRIVATE_DATA_DIR=<run\private-data-dir
build\test\tests.exe --log_level=test_suite -- c:\users\ci\%PRIVATE_DATA_DIR%
