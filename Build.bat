@echo off

if not exist build\ (
	mkdir build
)

cd build
:: Clear out CMakeCache
if exist CMakeFiles\ (
	rmdir /S /Q CMakeFiles
)
if exist CMakeCache.txt (
	del /S /Q CMakeCache.txt
)
cmake ../external %*%
cmake --build ./ --config Debug --parallel 4 -- /p:CL_MPcount=16
cmake --build ./ --config Release --parallel 4 -- /p:CL_MPcount=16
cmake --install ./ --config Debug
cmake --install ./ --config Release

:: Come back to root level
cd ..
