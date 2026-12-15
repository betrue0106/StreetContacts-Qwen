@echo off
rem Compile le plugin (build\StreetContacts.asi) et lance les tests, sans CMake.
rem SDK VISE : sdk\VISE-Offline-Luau-0.1.0-windows-x64\include par defaut,
rem ou set VISE_SDK=C:\chemin\vers\include   (le dossier qui contient vise.h)
setlocal
if not defined VISE_SDK set "VISE_SDK=%~dp0..\sdk\VISE-Offline-Luau-0.1.0-windows-x64\include"
if not defined VISE_SDK (
  echo VISE_SDK n'est pas defini. Exemple : set VISE_SDK=C:\SDK\VISE\include
  exit /b 1
)
if not exist "%VISE_SDK%\vise.h" (
  echo vise.h introuvable dans "%VISE_SDK%"
  exit /b 1
)
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
cd /d "%~dp0.."
if not exist build mkdir build
cd build
set CL=/std:c++20 /utf-8 /EHsc /O2 /MT /W4 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I"%VISE_SDK%" /nologo
cl /WX /permissive- /DVISE_PLUGIN_BUILD /LD ..\src\plugin.cpp ole32.lib user32.lib gdiplus.lib winmm.lib windowscodecs.lib /link /out:StreetContacts.asi || exit /b 2
for %%a in (version render app watch store loc sound companion invite bridge recreation pad lot0 foot) do (
  cl ..\tests\%%a_test.cpp ole32.lib user32.lib gdiplus.lib winmm.lib windowscodecs.lib || exit /b 3
  .\%%a_test.exe || exit /b 4
)
dumpbin /nologo /imports /exports StreetContacts.asi >imports.txt
echo OK : build\StreetContacts.asi