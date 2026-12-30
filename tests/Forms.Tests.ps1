# Проверка форм через тот же мост, что использует WPF.
param([ValidateSet('Debug','Release')]$Configuration='Debug')
$ErrorActionPreference='Stop'
$folder=Join-Path $PSScriptRoot "../JsonConfigurator.UI/bin/x64/$Configuration/net10.0-windows"
[Reflection.Assembly]::LoadFrom((Resolve-Path "$folder/JsonConfigurator.Interop.dll").Path) | Out-Null
$file=[IO.Path]::GetTempFileName()
$d=[JsonConfigurator.Interop.NativeDocument]::new()
function Expect-Failure($command,$argument) {
    try { $d.Execute($command,$argument) } catch [FormatException] { return }
    throw "Не отклонено $command"
}
try {
    $preset=(Resolve-Path "$folder/Presets/Export.json").Path
    $rows=$d.Execute('formPreset',$preset) | ConvertFrom-Json
    if ($rows[1].title -ne 'Включить экспорт' -or $rows[1].path -ne '/enabled') { throw 'x-ui.order' }
    $null=$d.Execute('formEdit','{"values":{"/enabled":"false"},"action":"add","path":"/files"}')
    Expect-Failure save $file
    if ((Get-Item $file).Length) { throw 'Перезапись' }
    Expect-Failure formEdit '{"values":{"/files/0/copies":"1.5"}}'
    Expect-Failure formEdit '{"values":{},"action":"remove","path":"/enabled"}'
    $null=$d.Execute('formEdit','{"values":{"/files/0/name":"Отчёт","/files/0/copies":"2","/format":"JSON"},"action":"enable","path":"/note"}')
    $null=$d.Execute('formEdit','{"values":{"/note":"текст"}}')
    $null=$d.Execute('save',$file)
    $raw=Get-Content -Raw $file
    $obj=$raw | ConvertFrom-Json
    if (!(Test-Json -Json $raw -SchemaFile $preset) -or $obj.enabled -or $obj.files[0].copies -ne 2 -or $obj.note -ne 'текст') { throw $raw }
    $null=$d.Execute('formEdit','{"values":{},"action":"remove","path":"/files/0"}')
    Expect-Failure validate ''
    $null=$d.Execute('undo','')
    if ($d.Execute('read','') -cne $raw) { throw 'Отмена' }
    $null=$d.Execute('formNew','')
    $null=$d.Execute('formOpen',$file)
    if ($d.Execute('read','') -cne $raw) { throw 'Открытие' }
    $d.Dispose()
    $d=[JsonConfigurator.Interop.NativeDocument]::new()
    $schema='{"title":"Тест","type":"array","x-ui":{"version":"1.1","editor":"form","id":"test"},"items":{"type":"object","properties":{"я/~":{"type":"number","maximum":3},"nil":{"type":"null"}},"required":["я/~","nil"]}}'
    Set-Content $file ($schema.Replace('1.1','2.0'))
    Expect-Failure formPreset $file
    Set-Content $file $schema
    $null=$d.Execute('formPreset',$file)
    $null=$d.Execute('formEdit','{"action":"add","path":"","values":{}}')
    $null=$d.Execute('formEdit','{"values":{"/0/я~1~0":"3.5"}}')
    Expect-Failure validate ''
    $null=$d.Execute('formEdit','{"values":{"/0/я~1~0":"2.5"}}')
    $null=$d.Execute('validate','')
    if ($d.Execute('read','/0/я~1~0') -ne '2.5') { throw 'Указатель' }
    "Forms $Configuration OK"
} finally { $d.Dispose(); Remove-Item -LiteralPath $file }

