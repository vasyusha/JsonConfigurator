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
    $preset=(Resolve-Path "$folder/Presets/Order.json").Path
    $rows=$d.Execute('formPreset',$preset) | ConvertFrom-Json
    if ($rows.path -contains '/address' -or !($rows | Where-Object path -eq '/total').readOnly) { throw 'Видимость' }
    Expect-Failure formEdit '{"values":{"/total":"1"}}'
    Expect-Failure formEdit '{"values":{"/address":"x"}}'
    $null=$d.Execute('formEdit','{"values":{"/delivery":"true","/qty":"3"}}')
    if ($d.Execute('read','/total') -ne '300' -or $d.Execute('view','') -notmatch 'Адрес \*') { throw 'Расчёт' }
    Expect-Failure validate ''
    $null=$d.Execute('formEdit','{"values":{},"action":"enable","path":"/address"}')
    $null=$d.Execute('formEdit','{"values":{"/address":"Дом","/qty":"1"}}')
    Expect-Failure validate ''
    $null=$d.Execute('formEdit','{"values":{"/qty":"6"}}')
    Expect-Failure save $file
    if ((Get-Item $file).Length) { throw 'Перезапись' }
    $null=$d.Execute('formEdit','{"values":{"/qty":"4"}}')
    $null=$d.Execute('save',$file)
    $null=$d.Execute('formOpen',$file)
    $obj=Get-Content -Raw $file | ConvertFrom-Json
    $obj.total=1
    $obj | ConvertTo-Json | Set-Content $file
    Expect-Failure formOpen $file
    $null=$d.Execute('formEdit','{"values":{"/delivery":"false"}}')
    if ($d.Execute('read','/address') -notmatch 'Дом') { throw 'Потеря адреса' }
    $null=$d.Execute('undo','')
    if ($d.Execute('read','/delivery') -ne 'true') { throw 'Отмена' }
    $d.Dispose()
    $d=[JsonConfigurator.Interop.NativeDocument]::new()
    $schema='{"title":"Тест","type":"array","x-ui":{"version":"1.2","editor":"form","id":"test"},"items":{"type":"object","required":["n","nums"],"properties":{"n":{"type":"integer","default":2},"nums":{"type":"array","items":{"type":"integer","default":3}},"v":{"type":"number","x-ui":{"compute":["div",["sum",["field","nums"]],["field","n"]]}},"label":{"type":"string","x-ui":{"compute":["if",["and",["exists","v"],["gt",["field","v"],1]],["concat","o","k"],"-"]}}},"x-ui":{"checks":[{"assert":["unique",["field","nums"]],"message":"Повтор"}]}}}'
    foreach ($bad in @($schema.Replace('"field","n"','"field","v"'),$schema.Replace('"div"','"run"'),$schema.Replace('"1.2"','"1.1'),$schema.Replace('"field","n"','"field","unknown"'))) {
        Set-Content $file $bad
        Expect-Failure formPreset $file
    }
    Set-Content $file $schema
    $null=$d.Execute('formPreset',$file)
    $null=$d.Execute('formEdit','{"values":{},"action":"add","path":""}')
    $add='{"values":{},"action":"add","path":"/0/nums"}'
    $null=$d.Execute('formEdit',$add)
    $null=$d.Execute('validate','')
    if ($d.Execute('read','/0/label') -ne '"ok"') { throw 'Цепочка' }
    Expect-Failure formEdit '{"values":{"/0/n":"0"}}'
    if ($d.Execute('read','/0/n') -ne '2') { throw 'Откат' }
    $null=$d.Execute('formEdit',$add)
    Expect-Failure validate ''
    "Rules $Configuration OK"
} finally { $d.Dispose(); Remove-Item -LiteralPath $file }

