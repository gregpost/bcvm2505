$preset = "arm"
$compiler = Get-Command arm-none-linux-gnueabihf-gcc -ErrorAction SilentlyContinue
if (-not $compiler) {
    $paths = @(
        "C:\Program Files\Arm\GNU Toolchain mingw-w64-x86_64-arm-none-linux-gnueabihf\bin\arm-none-linux-gnueabihf-gcc.exe",
        "C:\Program Files (x86)\Arm\GNU Toolchain mingw-w64-x86_64-arm-none-linux-gnueabihf\bin\arm-none-linux-gnueabihf-gcc.exe",
        "$env:USERPROFILE\AppData\Local\Arm\*\bin\arm-none-linux-gnueabihf-gcc.exe"
    )
    foreach ($p in $paths) { $compiler = Get-Item $p -ErrorAction SilentlyContinue; if ($compiler) { break } }
    if ($compiler) {
        $pathDir = Split-Path $compiler
        Write-Host "Found: $compiler`nAdd to PATH? (y/n)" -ForegroundColor Yellow
        if ((Read-Host) -eq 'y') { 
            [Environment]::SetEnvironmentVariable("PATH", "$env:PATH;$pathDir", [EnvironmentVariableTarget]::User)
            $env:PATH += ";$pathDir"
        }
    } else {
        Write-Host "Not found. Download? (y/n)" -ForegroundColor Yellow
        if ((Read-Host) -eq 'y') { Start-Process "https://developer.arm.com/-/media/Files/downloads/gnu/15.2.rel1/binrel/arm-gnu-toolchain-15.2.rel1-mingw-w64-x86_64-arm-none-linux-gnueabihf.msi" }
        exit 1
    }
}
Remove-Item -Recurse -Force build/$preset -ErrorAction SilentlyContinue
cmake --preset $preset
cmake --build --preset $preset
$exe = Get-ChildItem -Path build/$preset -Recurse -Filter bcvm_arm.exe | Select-Object -First 1
if ($exe) { Write-Host "SUCCESS: $($exe.FullName)" -ForegroundColor Green }
else { Write-Host "ERROR: No executable found" -ForegroundColor Red }