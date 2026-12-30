# Проверка распакованной версии в отдельной папке с минимальным PATH. Запускать отдельным pwsh.
param([Parameter(Mandatory)][string]$AuditFile,[string]$Archive="$PSScriptRoot/../release/JsonConfigurator-win-x64.zip")
$ErrorActionPreference='Stop'
$pwsh=(Get-Process -Id $PID).Path
$folder=[IO.Directory]::CreateTempSubdirectory().FullName
$app=Join-Path $folder 'Выпуск'
$profilePath=Join-Path $folder 'Профиль'
$previousPath=$env:Path
$previousLocal=$env:LOCALAPPDATA
$process=$null
try{
    $null=[IO.Directory]::CreateDirectory($profilePath)
    [IO.Compression.ZipFile]::ExtractToDirectory((Resolve-Path $Archive).Path,$app)
    $env:LOCALAPPDATA=$profilePath
    $env:Path="$env:SystemRoot/System32;$env:SystemRoot"
    $process=Start-Process -FilePath "$app/JsonConfigurator.exe" -WorkingDirectory $app -PassThru -WindowStyle Hidden
    foreach($n in 1..100){
        Start-Sleep -Milliseconds 150
        $process.Refresh()
        if($process.HasExited){throw "Ошибка запуска EXE $($process.ExitCode)"}
        if($process.MainWindowTitle -like '*Аудит*JsonConfigurator'){break}
    }
    if($process.MainWindowTitle -notlike '*Аудит*JsonConfigurator'){throw 'Не открылся аудит'}
    $modules=@($process.Modules|ForEach-Object FileName)
    if($modules -match 'Microsoft Visual Studio|\\VPlug\\'){throw 'Зависимость от среды разработки'}
    $modules|Where-Object {$_ -match '(JsonConfigurator.Interop|Ijwhost|MSVCP140|VCRUNTIME140_1|coreclr)\.dll$'}
    if(!$process.CloseMainWindow() -or !$process.WaitForExit(5000)){throw 'Закрытие EXE'}
    if($process.ExitCode){throw 'Ошибка выхода'}
    & $pwsh -NoProfile -STA -File "$PSScriptRoot/Check-WorkspaceWpf.ps1" -Configuration Release -AuditFile $AuditFile -Package $app
    if($LASTEXITCODE){throw 'Ошибка WPF в поставке'}
    "ZIP OK — $app"
}finally{
    $env:Path=$previousPath
    $env:LOCALAPPDATA=$previousLocal
    if($process -and !$process.HasExited){$null=$process.CloseMainWindow()}
    # Оставляем распакованную копию во временной папке для диагностики.
}