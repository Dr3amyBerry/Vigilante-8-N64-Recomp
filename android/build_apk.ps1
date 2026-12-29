param(
    [switch]$Install
)
$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $PSScriptRoot
$androidDir = $PSScriptRoot
$appMain = Join-Path $androidDir "app\src\main"
$outDir = Join-Path $androidDir "build"
$sdk = "$env:LOCALAPPDATA\Android\Sdk"
$buildTools = Join-Path $sdk "build-tools\35.0.0"
$platformJar = Join-Path $sdk "platforms\android-35\android.jar"
$ndk = Join-Path $sdk "ndk\27.1.12297006"

$aapt2 = Join-Path $buildTools "aapt2.exe"
$d8 = Join-Path $buildTools "d8.bat"
$zipalign = Join-Path $buildTools "zipalign.exe"
$apksigner = Join-Path $buildTools "apksigner.bat"
$adb = Join-Path $sdk "platform-tools\adb.exe"

# The second game is only there if its functions have been generated.
$libraries = @("libv8recomp.so", "libv82recomp.so") | Where-Object { Test-Path (Join-Path $root "build-android-arm64\$_") }
$cppShared = Join-Path $ndk "toolchains\llvm\prebuilt\windows-x86_64\sysroot\usr\lib\aarch64-linux-android\libc++_shared.so"

if ($libraries -notcontains "libv8recomp.so") { throw "Missing native library: libv8recomp.so" }

New-Item -ItemType Directory -Force -Path $outDir | Out-Null
$resFlat = Join-Path $outDir "res_flat"
$genSrc = Join-Path $outDir "gen"
$classesDir = Join-Path $outDir "classes"
$dexDir = Join-Path $outDir "dex"
$stageDir = Join-Path $outDir "stage"

foreach ($d in @($resFlat, $genSrc, $classesDir, $dexDir, $stageDir)) {
    if (Test-Path $d) { Remove-Item -Recurse -Force $d }
    New-Item -ItemType Directory -Force -Path $d | Out-Null
}

Write-Host "[1/6] Compiling resources with aapt2..."
& $aapt2 compile --dir (Join-Path $appMain "res") -o (Join-Path $resFlat "res.zip")
if ($LASTEXITCODE -ne 0) { throw "aapt2 compile failed" }

$baseApk = Join-Path $outDir "base_unaligned.apk"
& $aapt2 link `
    -I $platformJar `
    --manifest (Join-Path $appMain "AndroidManifest.xml") `
    -R (Join-Path $resFlat "res.zip") `
    --auto-add-overlay `
    --java $genSrc `
    --min-sdk-version 28 `
    --target-sdk-version 34 `
    -o $baseApk
if ($LASTEXITCODE -ne 0) { throw "aapt2 link failed" }

Write-Host "[2/6] Compiling pure Java sources..."
$javaFiles = @(Get-ChildItem -Path (Join-Path $appMain "java"), $genSrc -Recurse -Filter "*.java" | ForEach-Object { $_.FullName })
& javac -source 11 -target 11 -encoding UTF-8 -classpath $platformJar -d $classesDir $javaFiles
if ($LASTEXITCODE -ne 0) { throw "javac failed" }

Write-Host "[3/6] Dexing with d8..."
$classFiles = @(Get-ChildItem -Path $classesDir -Recurse -Filter "*.class" | ForEach-Object { $_.FullName })
& $d8 --min-api 28 --lib $platformJar --output $dexDir $classFiles
if ($LASTEXITCODE -ne 0) { throw "d8 failed" }

Write-Host "[4/6] Packaging DEX and ARM64 native libraries..."
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [System.IO.Compression.ZipFile]::Open($baseApk, [System.IO.Compression.ZipArchiveMode]::Update)
try {
    function Add-Entry($zipObj, $filePath, $entryName, $compLevel) {
        $existing = $zipObj.GetEntry($entryName)
        if ($existing) { $existing.Delete() }
        [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zipObj, $filePath, $entryName, $compLevel) | Out-Null
    }
    Add-Entry $zip (Join-Path $dexDir "classes.dex") "classes.dex" ([System.IO.Compression.CompressionLevel]::Optimal)
    # Strip debug symbols into a staged copy so APK is compact (~20 MB) and fast to install
    $stripExe = Join-Path $ndk "toolchains\llvm\prebuilt\windows-x86_64\bin\llvm-strip.exe"
    foreach ($library in $libraries) {
        $soStaged = Join-Path $stageDir $library
        Copy-Item -Force (Join-Path $root "build-android-arm64\$library") $soStaged
        if (Test-Path $stripExe) {
            & $stripExe --strip-unneeded $soStaged
        }
        # Store .so uncompressed for Android direct mmap (fast load)
        Add-Entry $zip $soStaged "lib/arm64-v8a/$library" ([System.IO.Compression.CompressionLevel]::NoCompression)
    }
    if (Test-Path $cppShared) {
        Add-Entry $zip $cppShared "lib/arm64-v8a/libc++_shared.so" ([System.IO.Compression.CompressionLevel]::NoCompression)
    }
} finally {
    $zip.Dispose()
}

Write-Host "[5/6] Zipaligning & signing APK..."
$alignedApk = Join-Path $outDir "Vigilante8Recomp-aligned.apk"
$finalApk = Join-Path $outDir "Vigilante8Recomp-arm64.apk"
if (Test-Path $alignedApk) { Remove-Item -Force $alignedApk }
if (Test-Path $finalApk) { Remove-Item -Force $finalApk }
& $zipalign -f -p 4 $baseApk $alignedApk
if ($LASTEXITCODE -ne 0) { throw "zipalign failed" }

$keystore = Join-Path $androidDir "v8debug.keystore"
if (!(Test-Path $keystore)) {
    & keytool -genkeypair -v -keystore $keystore -storepass android -alias v8recomp -keypass android -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=V8Recomp,OU=Dev,O=V8,L=NA,S=NA,C=US" | Out-Null
}
& $apksigner sign --ks $keystore --ks-pass pass:android --key-pass pass:android --out $finalApk $alignedApk
if ($LASTEXITCODE -ne 0) { throw "APK signing failed" }
& $apksigner verify $finalApk
if ($LASTEXITCODE -ne 0) { throw "APK verification failed" }
if ($LASTEXITCODE -ne 0) { throw "apksigner failed" }

$sizeMB = [Math]::Round((Get-Item $finalApk).Length / 1MB, 2)
Write-Host "[OK] Built APK: $finalApk ($sizeMB MB)"

if ($Install) {
    Write-Host "[6/6] Installing APK on connected Tecno device via ADB..."
    & $adb install -r $finalApk
    if ($LASTEXITCODE -ne 0) { throw "adb install failed" }
    Write-Host "[OK] Installed com.v8recomp.launcher on device!"
}
