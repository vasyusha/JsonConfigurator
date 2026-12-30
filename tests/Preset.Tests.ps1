# Запускать после сборки решения в 64-битном pwsh.
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug',
    [string]$AuditFile
)
$ErrorActionPreference = 'Stop'
$folder = Join-Path $PSScriptRoot "../JsonConfigurator.UI/bin/x64/$Configuration/net10.0-windows"
[Reflection.Assembly]::LoadFrom((Resolve-Path "$folder/JsonConfigurator.Interop.dll").Path) | Out-Null
$schema=Join-Path $folder 'Presets/ParameterAudit.json'
$tmp=[IO.Path]::GetTempFileName()
$session=[JsonConfigurator.Interop.NativeDocument]::new()
try {
    $sample='{"name":"КР","groups":[{"id":"01","name":"Стены","target":"instance","category":{"builtInCategory":"OST_Walls"},"parameters":[{"name":"Марка","op":"filled"}]}]}'
    if (!(Test-Json -Json $sample -SchemaFile $schema)){throw 'Схема'}
    if ($AuditFile -and !(Test-Json -LiteralPath $AuditFile -SchemaFile $schema)){throw 'КР'}
    $copy=Get-Content $schema -Raw|ConvertFrom-Json -AsHashtable -Depth 100
    $copy.'$defs'.group.properties.target.default='type'
    $copy.'$defs'.group.properties.target.'x-ui'.labels.type='Типоразмеры'
    $copy.'$defs'.group.properties.name.maxLength=3
    $copy.'$defs'.condition.properties.op.'x-ui'.labels.filled='Есть значение'
    $copy|ConvertTo-Json -Depth 100|Set-Content $tmp
    $null=$session.Execute('formPreset',$tmp)
    $v=$session.Execute('tableBegin','{"kind":"group"}')|ConvertFrom-Json
    $target=$v.fields|Where-Object path -eq '/groups/0/target'
    if($target.value -ne 'type' -or 'Типоразмеры' -notin $target.captions){throw 'Подписи или default'}
    $null=$session.Execute('formInput','{"values":{"/groups/0/name":"Дом"}}')
    $null=$session.Execute('tableApply','')
    $v=$session.Execute('tableBegin','{"kind":"row"}')|ConvertFrom-Json
    if('Есть значение' -notin ($v.fields|Where-Object path -like '*/op').captions){throw 'Операции'}
    $null=$session.Execute('tableCancel','')
    foreach($case in '2.0','https://example.invalid/schema','#/$defs/group'){
        $copy.'x-ui'.version=if($case -eq '2.0'){'2.0'}else{'1.3'}
        if($case -ne '2.0'){$copy.'$defs'.group.properties.name.'$ref'=$case}
        $copy|ConvertTo-Json -Depth 100|Set-Content $tmp
        $other=[JsonConfigurator.Interop.NativeDocument]::new()
        try {$null=$other.Execute('formPreset',$tmp);throw "Принято $case"} catch [FormatException] {} finally {$other.Dispose()}
    }
    $null=$session.Execute('formInput','{"values":{"/groups/0/name":"Стены"}}')
    $view=$session.Execute('tableView','')|ConvertFrom-Json
    if('/groups/0/name' -notin $view.summary.issues.path){throw 'Утеряно ограничение maxLength'}
    "Preset $Configuration OK"
} finally {$session.Dispose();Remove-Item -LiteralPath $tmp}
