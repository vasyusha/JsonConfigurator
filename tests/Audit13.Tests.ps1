# Транзакции и адреса tableInspector проверяются через тот же мост, что и WPF.
param([ValidateSet('Debug','Release')]$Configuration='Debug',[string]$AuditFile,[string]$ParameterFile)
$ErrorActionPreference='Stop'
$folder=Join-Path $PSScriptRoot "../JsonConfigurator.UI/bin/x64/$Configuration/net10.0-windows"
[Reflection.Assembly]::LoadFrom((Resolve-Path "$folder/JsonConfigurator.Interop.dll").Path)|Out-Null
$schema=(Resolve-Path "$folder/Presets/ParameterAudit.json").Path
$file=[IO.Path]::GetTempFileName()
$alt=[IO.Path]::GetTempFileName()
$d=[JsonConfigurator.Interop.NativeDocument]::new()
function Read-Grid($command='tableView',$body='') { $d.Execute($command,$body) | ConvertFrom-Json -Depth 64 }
function Send-Grid($command,$body='') { $null=$d.Execute($command,$body) }
function Reject-Grid($command,$body='') {
    try { Send-Grid $command $body } catch [FormatException] {return}
    throw "Не отклонено $command $body"
}
function Edit-Field($path,$text,[bool]$plain=$false) {
    Send-Grid formInput (@{values=@{$path=$text};plain=@{$path=$plain}}|ConvertTo-Json -Compress)
}
function New-Category($member,$text) {
    $v=Read-Grid tableBegin (@{kind='collection';collection=0;member=$member}|ConvertTo-Json)
    Edit-Field $v.dialog.path $text
}
function Assert-Tree($data) {
    if (![System.Text.Json.Nodes.JsonNode]::DeepEquals([System.Text.Json.Nodes.JsonNode]::Parse($data),
        [System.Text.Json.Nodes.JsonNode]::Parse($d.Execute('read','')))){throw 'Дерево изменено'}
}
try {
    Send-Grid formPreset $schema
    $v=Read-Grid tableBegin '{"kind":"group"}'
    if ($v.fields[0].value -ne '1'){throw 'id'}
    Edit-Field /groups/0/name Стены
    Send-Grid tableApply
    New-Category 0 OST_Walls
    Send-Grid tableApply
    New-Category 0 OST_Walls
    Reject-Grid tableApply
    Send-Grid tableCancel
    New-Category 1 '9223372036854775808'
    Reject-Grid tableApply
    Send-Grid tableCancel
    New-Category 1 '-1'
    Reject-Grid tableApply
    Send-Grid tableCancel
    New-Category 1 '9223372036854775807'
    Send-Grid tableApply
    if ((Read-Grid).collections[0].chips.Count -ne 2){throw 'категории'}
    $v=Read-Grid tableBegin '{"kind":"row"}'
    $p=$v.dialog.path
    Edit-Field "$p/name" Марка
    Edit-Field "$p/op" equals
    Edit-Field "$p/value" '001' $true
    Send-Grid tableApply
    Send-Grid validate
    if ((Read-Grid read).groups[0].parameters[0].value -cne '001'){throw 'строка'}
    # Первая правка может быть синтаксически неполной ещё до создания черновика.
    $before=$d.Execute('read','')
    $badInput=@{values=@{"$p/value"='['};tableView=$true}|ConvertTo-Json
    Reject-Grid formInput $badInput
    $feedback=Read-Grid tableFeedback $badInput
    if(!$feedback.staged -or !$feedback.summary.issueCount){throw 'Недоступен сброс неполного JSON'}
    Send-Grid tableCancel
    if((Read-Grid).staged -or $before -cne $d.Execute('read','')){throw 'Сброс изменил документ'}
    foreach($bad in 'true','null','2147483648','{}'){
        Edit-Field "$p/value" $bad
        if (!(Read-Grid).summary.issueCount){throw "принято $bad"}
        Send-Grid tableCancel
    }
    Edit-Field "$p/op" regex
    Edit-Field "$p/pattern" '['
    if (!(Read-Grid).summary.issueCount){throw 'regex'}
    Edit-Field "$p/pattern" '^A'
    Send-Grid tableApply
    Send-Grid validate
    if ((Read-Grid read).groups[0].parameters[0].PSObject.Properties['value']){throw 'старое значение'}
    Edit-Field "$p/op" NoOneOf
    Edit-Field "$p/values" '["001",-2147483648,1.25]'
    Send-Grid tableApply
    Send-Grid validate
    $data=$d.Execute('read','').Replace('NoOneOf','noOneOf')
    # Сортировка по подписи объединяет синонимы и сохраняет физические индексы.
    $sorted=[System.Text.Json.Nodes.JsonNode]::Parse($data)
    $rules=$sorted['groups'][0]['parameters']
    $rules.Add([System.Text.Json.Nodes.JsonNode]::Parse('{"name":"А","op":"absent"}'))
    $rules.Add([System.Text.Json.Nodes.JsonNode]::Parse('{"name":"Б","op":"NoOneOf","values":["001"]}'))
    [IO.File]::WriteAllText($file,$sorted.ToJsonString())
    Send-Grid formOpen $file
    foreach($order in '0,2,1','1,0,2'){
        $grid=Read-Grid tableMove '{"action":"sort","index":2}'
        if(($grid.items.index -join ',') -ne $order){throw 'Сортировка подписей'}
        Assert-Tree ($sorted.ToJsonString())
    }
    [IO.File]::WriteAllText($file,$data)
    Send-Grid formOpen $file
    Send-Grid validate
    Assert-Tree $data
    Send-Grid tableRemove '{"kind":"collection","collection":0,"index":0}'
    if ((Read-Grid read).groups[0].category[0].id -ne [long]::MaxValue){throw 'удаление'}
    Send-Grid tableMove '{"action":"tab","index":1}'
    $v=Read-Grid tableBegin '{"kind":"row"}'
    $f=$v.dialog.path
    if (($v.fields|Where-Object path -eq "$f/op").value -ne 'equals'){throw 'фильтр'}
    $id='sharedParameters'
    $a='11111111-2222-3333-4444-555555555555'
    $b='11111111-2222-3333-4444-666666666666'
    [IO.File]::WriteAllLines($alt,@("PARAM`t$a`tМарка`tTEXT","PARAM`t$b`tМарка`tTEXT"),[Text.Encoding]::Unicode)
    $load=@{id=$id;path=$alt}|ConvertTo-Json
    Send-Grid sourceLoad $load
    $find=@{id=$id;query='мАрКА'}|ConvertTo-Json
    if ((Read-Grid sourceFind $find).Count -ne 2){throw 'поиск'}
    [IO.File]::WriteAllText($alt,"PARAM`tzzz`tМарка")
    Reject-Grid sourceLoad $load
    Reject-Grid sourceLoad (@{id=$id;path="$alt.missing"}|ConvertTo-Json)
    Send-Grid sourceApply (@{path="$f/name";index=1}|ConvertTo-Json)
    Edit-Field "$f/value" '0.5'
    Send-Grid tableApply
    Send-Grid validate
    $row=(Read-Grid read).groups[0].filters[0]
    if ($row.guid -ne $b -or $row.name -ne 'Марка' -or $row.value -ne 0.5){throw 'ФОП'}
    $before=$d.Execute('read','')
    Send-Grid sourceApply (@{path="$f/name";index=0}|ConvertTo-Json)
    Send-Grid tableCancel
    Assert-Tree $before
    Send-Grid sourceApply (@{path="$f/name";index=0}|ConvertTo-Json)
    Send-Grid tableApply
    Send-Grid undo
    Assert-Tree $before
    Edit-Field "$f/guid" invalid
    if (!(Read-Grid).summary.issueCount){throw 'принят неверный GUID'}
    Send-Grid tableCancel
    foreach($code in 'filled','empty','exists','absent','oneOf'){
        Edit-Field "$f/op" $code
        if ($code -eq 'oneOf'){ Edit-Field "$f/values" "001`n002" $true }
        Send-Grid tableApply
        Send-Grid validate
    }
    if ((Read-Grid read).groups[0].filters[0].values[1] -cne '002'){throw 'строки'}
    Send-Grid tableRemove '{"kind":"collection","collection":0,"index":0}'
    Send-Grid validate
    if ((Read-Grid read).groups[0].PSObject.Properties['category']){throw 'пустая категория'}
    if ($ParameterFile) {
        $count=$d.Execute('sourceLoad',(@{id=$id;path=$ParameterFile}|ConvertTo-Json))
        if ([int]$count -lt 1){throw 'пустой ФОП'}
        "ФОП — $count"
    }
    if ($AuditFile) {
        $data=[IO.File]::ReadAllText($AuditFile)
        [IO.File]::WriteAllText($file,$data)
        Send-Grid formOpen $file
        Send-Grid validate
        Assert-Tree $data
        $v=Read-Grid
        if ($v.summary.issueCount -or $v.navigation.Count -ne 47){throw 'КР'}
        Send-Grid save $alt
        Send-Grid formOpen $alt
        Assert-Tree $data
        $kr=Read-Grid read
        "КР — $($kr.groups.Count), $($kr.groups.filters.Count), $($kr.groups.parameters.Count)"
        Send-Grid tableMove '{"action":"group","index":0}'
        Edit-Field /groups/0/name 'КР — проверка'
        Send-Grid tableApply
        $expected=[System.Text.Json.Nodes.JsonNode]::Parse($data)
        $expected['groups'][0]['name']=[System.Text.Json.Nodes.JsonValue]::Create('КР — проверка')
        Assert-Tree ($expected.ToJsonString())
        Send-Grid undo
        Assert-Tree $data
    }
    foreach($type in 'json','tsv'){
        $spec=[IO.File]::ReadAllText($schema).Replace('"type": "sharedParameters"',('"type": "'+$type+'", "indices":{"name":1,"guid":2},"recordType":"R"'))
        [IO.File]::WriteAllText($file,$spec)
        $catalog=if($type -eq 'tsv'){"R`tМарка`t$a"}else{ConvertTo-Json -InputObject @(@{name='Марка';guid=$a})}
        [IO.File]::WriteAllText($alt,$catalog)
        $d.Dispose()
        $d=[JsonConfigurator.Interop.NativeDocument]::new()
        Send-Grid formPreset $file
        Send-Grid sourceLoad $load
        if ((Read-Grid sourceFind $find).label -notlike "*$a*"){throw $type}
    }
    "Audit 1.3 $Configuration OK"
} finally {
    $d.Dispose()
    Remove-Item -LiteralPath $file,$alt
}

