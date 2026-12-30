# Выполнять в отдельном 64-битном процессе pwsh после сборки решения.
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug',
    [string]$AuditFile
)
$ErrorActionPreference = 'Stop'
$folder = Join-Path $PSScriptRoot "../JsonConfigurator.UI/bin/x64/$Configuration/net10.0-windows"
[Reflection.Assembly]::LoadFrom((Resolve-Path "$folder/JsonConfigurator.Interop.dll").Path) | Out-Null
$editor = [JsonConfigurator.Interop.NativeDocument]::new()
$null=$editor.Execute('formPreset',"$folder/Presets/ParameterAudit.json")
function Reject-Document($patch){
    $null=$free.Execute('init',$sample)
    $null=$free.Execute('patch',$patch)
    [IO.File]::WriteAllText($temp,$free.Execute('read',''))
    try {$null=$editor.Execute('formOpen',$temp);throw "Пропущена ошибка $patch"} catch [FormatException] {}
}
$free = [JsonConfigurator.Interop.NativeDocument]::new()
$temp = Join-Path ([IO.Path]::GetTempPath()) ("КР-" + [guid]::NewGuid() + ".json")
try {
    $sample = '{"name":"КР","extra":{"код":"001"},"groups":[{"id":"01","name":"Стены","target":"instance","category":[{"id":[-2,9223372036854775807],"builtInCategory":["OST_Walls","OST_Floors"]}],"filters":[{"name":"Материал","op":"noOneOf","values":["01",1,1.25]}],"parameters":[{"name":"Марка","op":"filled","custom":true}],"messages":{"group":"Проверка"}}]}'
    $cases = @(
        @('"/name"', '""'),
        @('"/groups"', '[]'),
        @('"/groups/0/id"', '1'),
        @('"/groups/0/target"', '"bad"'),
        @('"/groups/0/messages/group"', '" "'),
        @('"/groups/0/category"', '{"id":-1}'),
        @('"/groups/0/category"', '{"id":9223372036854775808}'),
        @('"/groups/0/category"', '{"bad":1}'),
        @('"/groups/0/category"', '{"builtInCategory":[]}'),
        @('"/groups/0/parameters"', '[]'),
        @('"/groups/0/parameters/0/op"', '"bad"'),
        @('"/groups/0/parameters/0/guid"', '"wrong"'),
        @('"/groups/0/parameters/0/owner"', '"instance"'),
        @('"/groups/0/parameters/0/message"', 'false'),
        @('"/groups/0/parameters/0"', '{"name":"x","op":"regex","pattern":"["}'),
        @('"/groups/0/filters/0/values"', '[null]'),
        @('"/groups/0/filters/0/values"', '[true]'),
        @('"/groups/0/filters/0/values"', '[2147483648]'),
        @('"/groups/0/filters/0/values"', '[]')
    )
    foreach ($case in $cases) {
        $patch = '[{"op":"add","path":' + $case[0] + ',"value":' + $case[1] + '}]'
        Reject-Document $patch
    }
    foreach ($patch in @('[{"op":"copy","from":"/groups/0","path":"/groups/-"}]',
                         '[{"op":"remove","path":"/groups/0/category"},{"op":"remove","path":"/groups/0/filters"}]')) {
        Reject-Document $patch
    }
    [IO.File]::WriteAllText($temp,$sample)
    $null=$editor.Execute('formOpen',$temp)
    $null=$editor.Execute('tableMove','{"action":"row","index":0}')
    $null=$editor.Execute('formInput','{"values":{"/groups/0/parameters/0/op":"equals"}}')
    $null=$editor.Execute('formInput','{"values":{"/groups/0/parameters/0/value":"42"}}')
    $null=$editor.Execute('tableApply','')
    $editor.Execute('save',$temp) | Out-Null
    $saved = [IO.File]::ReadAllText($temp)
    $result = $saved | ConvertFrom-Json
    if (!$result.groups[0].parameters[0].custom -or $result.extra.код -cne '001' -or
        $result.groups[0].parameters[0].value -is [string] -or $result.groups[0].parameters[0].value -ne 42) { throw 'Потеря поля или типа' }
    $null=$editor.Execute('tableRemove','{"kind":"row"}')
    try { $editor.Execute('save',$temp); throw 'Сохранён неполный черновик' }
    catch [System.FormatException] {}
    if ([IO.File]::ReadAllText($temp) -cne $saved) { throw 'Повреждён исходный файл' }
    [IO.File]::WriteAllText($temp,'{"groups":[],"x":1.230000000000000000001}')
    $probe=[JsonConfigurator.Interop.NativeDocument]::new()
    try {
        $null=$probe.Execute('probe',$temp)
        if (($probe.Execute('matches',"$folder/Presets")|ConvertFrom-Json).kind -contains 'form'){throw 'Ошибка распознавания'}
        $free.OpenFreeFrom($probe,$temp)
    } finally {$probe.Dispose()}
    if ($free.Execute('read','/x') -cne '1.230000000000000000001') { throw 'Ошибка точности' }
    if ($AuditFile) {
        $path = (Resolve-Path -LiteralPath $AuditFile).Path
        # Проверяем защиту занятого пути, затем освобождаем его для проверки эквивалентности.
        $null=$editor.Execute('formOpen',$path)
        try { $null=$editor.Execute('save',$temp); throw 'Перезаписан открытый документ' }
        catch [FormatException] { if($_.Exception.Message -notlike '*другом режиме*'){throw} }
        $null=$free.Execute('newFree','object')
        $editor.Execute('save',$temp) | Out-Null
        if (![System.Text.Json.Nodes.JsonNode]::DeepEquals(
            [System.Text.Json.Nodes.JsonNode]::Parse([IO.File]::ReadAllText($path)),
            [System.Text.Json.Nodes.JsonNode]::Parse([IO.File]::ReadAllText($temp)))) { throw 'Изменилось содержимое' }
    }
    "Audit $Configuration OK"
}
finally {
    $editor.Dispose()
    $free.Dispose()
    if ([IO.File]::Exists($temp)) { [IO.File]::Delete($temp) }
}
