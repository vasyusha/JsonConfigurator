# Сравнение экспорта с контрольным деревом и одной ожидаемой правкой.
param([ValidateSet('Debug','Release')]$Configuration='Debug',[string]$AuditFile)
$ErrorActionPreference='Stop'
$dir=(Resolve-Path "$PSScriptRoot/../JsonConfigurator.UI/bin/x64/$Configuration/net10.0-windows").Path
[Reflection.Assembly]::LoadFrom("$dir/JsonConfigurator.Interop.dll")|Out-Null
$schema="$dir/Presets/ParameterAudit.json"
$editor=[JsonConfigurator.Interop.NativeDocument]::new()
$probe=[JsonConfigurator.Interop.NativeDocument]::new()
$copyPath=[IO.Path]::GetTempFileName()
function Assert-Tree($expected){
    $actual=[System.Text.Json.Nodes.JsonNode]::Parse($editor.Execute('read',''))
    if(![System.Text.Json.Nodes.JsonNode]::DeepEquals($expected,$actual)){throw 'Расхождение дерева'}
}
function Move-Grid($action,$index){
    $null=$editor.Execute('tableMove',(@{action=$action;index=$index}|ConvertTo-Json))
}
function Assert-Selection {
    $v=$editor.Execute('tableView','')|ConvertFrom-Json
    if($v.group -ne 0 -or $v.row -ne 0 -or $v.tab -ne 0){throw 'Потеря выделения'}
}
try {
    $data=if($AuditFile){[IO.File]::ReadAllText($AuditFile)}else{
        '{"name":"КР","groups":[{"id":"01","name":"Стены","target":"instance","category":{"id":[-2,-3],"builtInCategory":["OST_Walls","OST_Floors"]},"parameters":[{"name":"Код","op":"oneOf","owner":"type","values":["001","002"],"message":"Проверка","extra":42}]}]}'
    }
    $original=[System.Text.Json.Nodes.JsonNode]::Parse($data)
    $changed=$original.DeepClone()
    $changed['groups'][0]['parameters'][0]['message']=[System.Text.Json.Nodes.JsonValue]::Create('Тест КР')
    [IO.File]::WriteAllText($copyPath,$data)
    $null=$probe.Execute('probe',$copyPath)
    $choices=$probe.Execute('matches',"$dir/Presets")|ConvertFrom-Json
    if(($choices.kind -join ',') -ne 'form,free' -or $schema.Replace('/','\') -notin ($choices.file|Where-Object {$_}|ForEach-Object {$_.Replace('/','\')})){throw 'Распознавание'}
    # Имитируем обновление поверх старого каталога без изменения файлов сборки.
    $catalog=New-Item -ItemType Directory -Path (Join-Path $env:TEMP ([guid]::NewGuid().ToString()))
    $primary=Join-Path $catalog.FullName 'ParameterAudit.json'
    $previous=Join-Path $catalog.FullName 'ParameterAudit.1.3.json'
    try {
        Copy-Item -LiteralPath $schema -Destination $primary
        Copy-Item -LiteralPath $schema -Destination $previous
        $options=$probe.Execute('matches',$catalog.FullName)|ConvertFrom-Json
        if (($options.kind -join ',') -ne 'form,free' -or [IO.Path]::GetFullPath($options[0].file) -ne $primary){throw 'Дубликат аудита'}
        Remove-Item -LiteralPath $previous
        [IO.File]::WriteAllText($primary,'{')
        if (($probe.Execute('matches',$catalog.FullName)|ConvertFrom-Json).kind -ne 'free'){throw 'Повреждённая схема'}
    } finally {
        foreach($file in $primary,$previous){if(Test-Path -LiteralPath $file){Remove-Item -LiteralPath $file}}
        Remove-Item -LiteralPath $catalog.FullName
    }
    $null=$editor.Execute('formPreset',$schema)
    $editor.OpenFormFrom($probe,$copyPath)
    Assert-Tree $original
    foreach($undo in $true,$false){
        Move-Grid group 0
        Move-Grid row 0
        $null=$editor.Execute('formInput','{"values":{"/groups/0/parameters/0/message":"Тест КР"}}')
        $null=$editor.Execute('tableApply','')
        Assert-Tree $changed
        Assert-Selection
        if($undo){
            $null=$editor.Execute('undo','')
            Assert-Selection
            Assert-Tree $original
        }
        $null=$editor.Execute('save',$copyPath)
        $null=$editor.Execute('formOpen',$copyPath)
        if($undo){Assert-Tree $original}else{Assert-Tree $changed}
    }
    "Сравнение $Configuration OK — $($original['groups'].Count) групп"
    [IO.File]::WriteAllText($copyPath,'{"name":"Тест","groups":[{"id":"1","name":"А","target":"type","category":[{"id":[-2,-3],"builtInCategory":"OST_Walls"},{"id":-4}],"parameters":[{"name":"А","op":"filled"}]}]}')
    $null=$editor.Execute('formOpen',$copyPath)
    Move-Grid group 0
    $null=$editor.Execute('tableMove','{"action":"chip","collection":0,"index":0}')
    $null=$editor.Execute('formInput','{"values":{"/groups/0/category/0/id/0":"-4"}}')
    try {$null=$editor.Execute('tableApply','');throw 'Редактирование допускает повтор категории'} catch [FormatException] {}
    $null=$editor.Execute('tableCancel','')
    $null=$editor.Execute('tableMove','{"action":"chip","collection":0,"index":0}')
    $null=$editor.Execute('formInput','{"values":{"/groups/0/category/0/id/0":"-1"}}')
    try {$null=$editor.Execute('tableApply','');throw 'Принят запрещённый ID'} catch [FormatException] {}
    $null=$editor.Execute('formInput','{"values":{"/groups/0/category/0/id/0":"-5"}}')
    $null=$editor.Execute('tableApply','')
    $category=($editor.Execute('read','')|ConvertFrom-Json).groups[0].category
    if(($category[0].id -join ',') -ne '-5,-3' -or $category[0].builtInCategory -ne 'OST_Walls' -or $category[1].id -ne -4){throw 'Изменены соседние категории'}
    $null=$editor.Execute('tableRemove','{"kind":"collection","collection":0,"index":1}')
    $category=($editor.Execute('read','')|ConvertFrom-Json).groups[0].category
    if($category[0].id.Count -ne 1 -or $category[0].id[0] -ne -5 -or $category[0].builtInCategory -ne 'OST_Walls'){throw 'Удаление листа'}
    Move-Grid row 0
    $null=$editor.Execute('formInput','{"values":{"/groups/0/parameters/0/name":"Черновик"}}')
    try {Move-Grid tab 1;throw 'Переход из черновика'} catch [FormatException] {}
    $null=$editor.Execute('tableCancel','')
    $null=$editor.Execute('tableRemove','{"kind":"row"}')
    $v=$editor.Execute('tableView','')|ConvertFrom-Json
    if($v.row -ne -1 -or $v.items.Count -or !$v.summary.issueCount){throw 'Удаление последней проверки'}
    $null=$editor.Execute('undo','')
    Assert-Selection
    "Категории $Configuration OK"
} finally {
    $editor.Dispose()
    $probe.Dispose()
    Remove-Item -LiteralPath $copyPath
}
