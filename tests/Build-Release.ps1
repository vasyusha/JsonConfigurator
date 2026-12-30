# Собирает поставку из явного перечня файлов. Запускать в PowerShell 7.
param([string]$Destination=(Join-Path $PSScriptRoot '../release'),[switch]$SkipBuild)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/..").Path
if(!$SkipBuild){
    $finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
    $msbuild=& $finder -latest -products '*' -requires Microsoft.Component.MSBuild -find 'MSBuild/Current/Bin/amd64/MSBuild.exe' | Select-Object -First 1
    if(!$msbuild){throw 'Не найден MSBuild x64.'}
    & $msbuild "$root/JsonConfigurator.slnx" -restore -p:Configuration=Release -p:Platform=x64 -v:q -nologo
    if($LASTEXITCODE){throw 'Ошибка сборки Release x64.'}
}
$bin="$root/JsonConfigurator.UI/bin/x64/Release/net10.0-windows"
$dest=[IO.Directory]::CreateDirectory($Destination).FullName
$zip=Join-Path $dest 'JsonConfigurator-win-x64.zip'
$files=[ordered]@{}
foreach($name in 'JsonConfigurator.exe','JsonConfigurator.dll','JsonConfigurator.Interop.dll','Ijwhost.dll','JsonConfigurator.runtimeconfig.json','JsonConfigurator.deps.json','AI_PRESETS.md'){
    $files[$name]="$bin/$name"
}
foreach($name in 'ParameterAudit.json','InspectionPlan.json','Export.json','Order.json'){
    $files["Presets/$name"]="$bin/Presets/$name"
}
$files['INSTALL.md']="$root/docs/INSTALL.md"
$files['LICENSE-nlohmann.txt']="$root/JsonConfigurator.Core/third_party/nlohmann/LICENSE.MIT"
foreach($path in $files.Values){if(![IO.File]::Exists($path)){throw "Нет файла $path"}}
# Не допускаем публикации локальных путей отладочных символов и профиля разработчика.
foreach($path in $files.Values){
    $bytes=[IO.File]::ReadAllBytes($path)
    foreach($encoding in [Text.Encoding]::UTF8,[Text.Encoding]::Unicode){
        if($env:USERPROFILE -and $encoding.GetString($bytes).Contains($env:USERPROFILE,[StringComparison]::OrdinalIgnoreCase)){
            throw "В файле остался путь профиля пользователя — $path"
        }
    }
}
$temp="$zip.$([guid]::NewGuid()).tmp"
try{
    $archive=[IO.Compression.ZipFile]::Open($temp,'Create')
    try{
        foreach($pair in $files.GetEnumerator()){
            $null=[IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive,$pair.Value,$pair.Key)
        }
    }finally{$archive.Dispose()}
    [IO.File]::Move($temp,$zip,$true)
}finally{[IO.File]::Delete($temp)}
$zip