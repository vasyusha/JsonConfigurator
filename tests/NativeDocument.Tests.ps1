param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug')
# Выполнять в отдельном 64-битном pwsh после сборки решения.
$ErrorActionPreference = 'Stop'
$directory = Join-Path $PSScriptRoot "../JsonConfigurator.UI/bin/x64/$Configuration/net10.0-windows"
[Reflection.Assembly]::LoadFrom((Resolve-Path "$directory/JsonConfigurator.Interop.dll").Path) | Out-Null
$free = [JsonConfigurator.Interop.NativeDocument]::new()
$audit = [JsonConfigurator.Interop.NativeDocument]::new()
try {
    $snapshot = $free.Execute('init', '{"а/~":[null,true,"001",0.12345678901234567890123]}')
    if (!$snapshot.Contains('0.12345678901234567890123')) { throw 'Потеря точности' }
    $audit.Execute('init','{"name":"Тест","groups":[]}') | Out-Null
    $audit.Execute('patch','[{"op":"add","path":"/groups/-","value":{"id":"1","name":"Стены","target":"instance","parameters":[]}}]') | Out-Null
    $free.Execute('patch','[{"op":"replace","path":"/а~1~0/0","value":-4},{"op":"add","path":"/а~1~0/-","value":false}]') | Out-Null
    if ($free.Execute('read','/а~1~0/0') -ne '-4') { throw 'JSON Pointer' }
    $before = $free.Execute('read','')
    try {
        $free.Execute('patch','[{"op":"remove","path":"/а~1~0/1"},{"op":"remove","path":"/нет"}]')
        throw 'Ожидалась ошибка'
    } catch [System.FormatException] {}
    if ($free.Execute('read','') -cne $before) { throw 'Частичное изменение' }
    $free.Execute('undo','') | Out-Null
    if ($free.Execute('read','') -cne $snapshot) { throw 'Ошибка отмены' }
    if ($audit.Execute('read','/groups/0/name') -cne '"Стены"') { throw 'Смешение документов' }
    $audit.Execute('undo','') | Out-Null
    if ($audit.Execute('read','/groups') -ne '[]') { throw 'Ошибка отмены аудита' }
    Write-Output "NativeDocument $Configuration OK"
} finally {
    $free.Dispose()
    $audit.Dispose()
}
