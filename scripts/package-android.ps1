param([switch]$ReuseData,[string]$PrivateRoot,[string]$ToolRoot="build-fast")
$kit=Test-Path "prepare.cpp"
if($kit -and !$PrivateRoot){$PrivateRoot='build-fast/windows/private'}
$inputDir=if($PrivateRoot){(Resolve-Path $PrivateRoot -ErrorAction Stop).Path}else{$PWD.Path}
$jpDisc=if($PrivateRoot){'original.iso'}else{'build-fast/win/test-profile/disc.iso'}
$ErrorActionPreference='Stop'
$env:JAVA_HOME=(Resolve-Path "$ToolRoot/jdk-17.0.21.1+2").Path
$env:Path="$env:JAVA_HOME\bin;$env:Path"
$tools=(Resolve-Path "$ToolRoot/sdk/build-tools/35.0.0").Path
$android=(Resolve-Path "$ToolRoot/sdk/platforms/android-35/android.jar").Path
$b=(Resolve-Path build-fast).Path
$tmp="$b\apk-$([guid]::NewGuid().ToString('N'))"
$assets="$tmp\assets"
function Check-Step { if($LASTEXITCODE -ne 0){throw "Exit $LASTEXITCODE"} }
foreach($folder in $assets,"$tmp\classes","$tmp\package","$assets\locales","$assets\translations\pt-BR"){
 New-Item -ItemType Directory -Force $folder | Out-Null
}
Copy-Item locales/*.json "$assets\locales"
Copy-Item translations/pt-BR/*.json "$assets\translations\pt-BR"
$entries=Get-ChildItem $assets -File -Recurse | ForEach-Object { $_.FullName.Substring($assets.Length+1).Replace('\','/') }
[IO.File]::WriteAllText("$assets\bundle.txt",($entries -join "`n"),[Text.Encoding]::ASCII)
if(!$ReuseData){
 $zip=[IO.Compression.ZipFile]::Open("$tmp\LondonData.zip",'Create')
 try {
  foreach($pattern in 'generated/disc.json','generated/c70ea260*.exe','generated/english/disc.json','generated/english/f7825e61*.exe','generated/english/disc.iso',$jpDisc){
   $file=Get-Item (Join-Path $inputDir $pattern)
   if(!$file -or $file.Count -gt 1){throw $pattern}
   $name=if($pattern -eq $jpDisc){'original.iso'}else{$file.FullName.Substring($inputDir.Length+1).Replace('\','/')}
   "$name $($file.Length) $((Get-FileHash $file.FullName).Hash)" | Add-Content "$tmp\private.txt" -Encoding ascii
   [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,$file.FullName,$name,'NoCompression') | Out-Null
  }
 }finally{$zip.Dispose()}
 Copy-Item "$tmp\LondonData.zip","$tmp\private.txt" $b
}
Copy-Item "$b\private.txt" $assets
$sdl=if($kit){"$b/android-arm64-v8a/_deps/sdl3-src"}else{"$b/portable/SDL-release-3.2.28"}
if(!(Test-Path $sdl)){$sdl="$ToolRoot/portable/SDL-release-3.2.28"}
$java=(Get-ChildItem "$sdl/android-project/app/src/main/java/org/libsdl/app/*.java").FullName
javac.exe -encoding UTF-8 -source 8 -target 8 -bootclasspath "$tools\core-lambda-stubs.jar;$android" -d "$tmp\classes" @java android/ImportActivity.java
Check-Step
jar.exe cf "$tmp\classes.jar" -C "$tmp\classes" .
Check-Step
& "$tools\d8.bat" --lib $android --min-api 26 --output "$tmp\package" "$tmp\classes.jar"
Check-Step
foreach($abi in 'arm64-v8a','x86_64'){
 $lib="$tmp\package\lib\$abi"
 New-Item -ItemType Directory -Force $lib | Out-Null
 foreach($so in 'libmain.so','libprogram.so','libprogram_en.so','sdl/libSDL3.so'){
  if($kit -and $so -eq 'sdl/libSDL3.so'){$so='_deps/sdl3-build/libSDL3.so'}
  Copy-Item "$b/android-$abi/$so" $lib
 }
}
& "$tools\aapt2.exe" link -o "$tmp\unsigned.apk" -I $android --manifest android/AndroidManifest.xml
Check-Step
jar.exe uf "$tmp\unsigned.apk" -C "$tmp\package" . -C "$tmp" assets
Check-Step
& "$tools\zipalign.exe" -f 4 "$tmp\unsigned.apk" "$tmp\aligned.apk"
Check-Step
$key="$b\london-debug.jks"
if(!(Test-Path $key)){
 keytool.exe -genkeypair -keystore $key -storepass android -keypass android -alias londondebug -keyalg RSA -keysize 2048 -validity 10000 -dname 'CN=London Local'
 Check-Step
}
& "$tools\apksigner.bat" sign --ks $key --ks-pass pass:android --out "$b\LondonRecompiled.apk" "$tmp\aligned.apk"
Check-Step
& "$tools\apksigner.bat" verify --verbose "$b\LondonRecompiled.apk"
Check-Step
& "$tools\aapt.exe" dump badging "$b\LondonRecompiled.apk" | Select-String 'native-code|sdkVersion|launchable-activity'
Check-Step
$archive=[IO.Compression.ZipFile]::OpenRead("$b\LondonRecompiled.apk")
try{
 foreach($name in $entries){
  if(!$archive.GetEntry("assets/$name")){throw "Missing asset $name"}
 }
}finally{$archive.Dispose()}
