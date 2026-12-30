# Этап 1. Контракт текущего редактора и проверка примера проектируемого профиля.
param([ValidateSet('Debug','Release')]$Configuration='Debug')
$ErrorActionPreference='Stop'
$assembly=Join-Path $PSScriptRoot "../JsonConfigurator.UI/bin/x64/$Configuration/net10.0-windows/JsonConfigurator.Interop.dll"
[Reflection.Assembly]::LoadFrom((Resolve-Path $assembly).Path) | Out-Null
$schema=Join-Path $PSScriptRoot '../docs/ParameterAudit.slice.draft.json'
$example=(Get-Content $schema -Raw | ConvertFrom-Json).examples[0] | ConvertTo-Json -Depth 15
if (!(Test-Json -Json $example -SchemaFile $schema)) {throw 'Пример не соответствует схеме'}
$d=[JsonConfigurator.Interop.NativeDocument]::new()
function Send-Command($cmd,$body=''){ $null=$d.Execute($cmd,$body) }
function Reject-Export {
    try {Send-Command validate;throw 'Принят неполный документ'} catch [FormatException] {}
}
function Assert-AuditState($expected){
    if ($d.Execute('read','') -cne $expected){throw 'Изменилось дерево документа'}
}
try {
    Send-Command formPreset (Join-Path (Split-Path $assembly) 'Presets/ParameterAudit.json')
    Reject-Export
    Send-Command formInput '{"values":{"/name":"Пример"}}'
    Send-Command tableApply
    Send-Command tableBegin '{"kind":"group"}'
    Send-Command formInput '{"values":{"/groups/0/id":"01","/groups/0/name":"Стены"}}'
    Send-Command tableApply
    Reject-Export
    Send-Command tableBegin '{"kind":"collection","collection":0,"member":0}'
    Send-Command formInput '{"values":{"/groups/0/category/builtInCategory":"OST_Walls"}}'
    Send-Command tableApply
    Send-Command tableBegin '{"kind":"row"}'
    Send-Command formInput '{"values":{"/groups/0/parameters/0/name":"Марка"}}'
    Send-Command tableApply
    Send-Command validate
    $first=$d.Execute('read','')
    if (![System.Text.Json.Nodes.JsonNode]::DeepEquals([System.Text.Json.Nodes.JsonNode]::Parse($example),
        [System.Text.Json.Nodes.JsonNode]::Parse($first))){throw 'Несовпадение примера'}
    Send-Command tableMove '{"action":"tab","index":1}'
    Send-Command tableBegin '{"kind":"row"}'
    Send-Command formInput '{"values":{"/groups/0/filters/0/name":"Марка","/groups/0/filters/0/value":"001"},"plain":{"/groups/0/filters/0/value":true}}'
    Send-Command tableApply
    if ($d.Execute('read','/groups/0/filters/0/value') -cne '"001"'){throw 'Тип строки'}
    Send-Command tableRemove '{"kind":"collection","collection":0,"index":0}'
    Send-Command validate
    Send-Command tableMove '{"action":"row","index":0}'
    Send-Command formInput '{"values":{"/groups/0/filters/0/op":"exists"}}'
    Send-Command tableApply
    if ($d.Execute('read','/groups/0/filters/0') -match '"value"'){throw 'Аргумент'}
    Send-Command tableRemove '{"kind":"row"}'
    Reject-Export
    if ($d.Execute('read','') -match '"filters"'){throw 'Последний фильтр'}
    1..4|ForEach-Object {Send-Command undo}
    Assert-AuditState $first
    Send-Command tableBegin '{"kind":"group"}'
    Send-Command formInput '{"values":{"/groups/1/id":"01","/groups/1/name":"Двери","/groups/1/target":"type"}}'
    try {Send-Command tableApply;throw 'Повторный ID принят'} catch [FormatException] {}
    Assert-AuditState $first
    Send-Command formInput '{"values":{"/groups/1/id":"02"}}'
    Send-Command tableApply
    $both=$d.Execute('read','')
    Send-Command tableRemove '{"kind":"group"}'
    Assert-AuditState $first
    Send-Command undo
    Assert-AuditState $both
    "Audit baseline $Configuration OK"
} finally {$d.Dispose()}
