@echo off
rem Reformate src\ et tests\ selon .clang-format. clang-format : LLVM, ou "py -m pip install --user clang-format".
setlocal
cd /d "%~dp0.."
set CF=clang-format
where clang-format >nul 2>nul || for /f "delims=" %%p in ('py -3 -c "import clang_format,os;print(os.path.join(os.path.dirname(clang_format.__file__),'data','bin','clang-format.exe'))"') do set "CF=%%p"
for /r src %%f in (*.hpp *.cpp) do "%CF%" -i "%%f" || exit /b 1
for /r tests %%f in (*.hpp *.cpp) do "%CF%" -i "%%f" || exit /b 1
echo OK : code reformate
