$preset = "win"
Remove-Item -Recurse -Force build/$preset -ErrorAction SilentlyContinue
cmake --preset $preset
cmake --build --preset $preset
$exe = Get-ChildItem -Path build/$preset/Release -Filter bcvm_win.exe | Select-Object -First 1
if ($exe) { Write-Host "SUCCESS: $($exe.FullName)" -ForegroundColor Green }
else { Write-Host "ERROR: No executable found" -ForegroundColor Red }