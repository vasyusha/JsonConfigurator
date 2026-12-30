# Повтор, перестановка и копирование проверяются в отдельных сеансах на временных файлах.
param([ValidateSet('Debug','Release')]$Configuration='Debug',[string]$AuditFile)
$ErrorActionPreference='Stop'
$dir=(Resolve-Path "$PSScriptRoot/../JsonConfigurator.UI/bin/x64/$Configuration/net10.0-windows").Path
[void][Reflection.Assembly]::LoadFrom("$dir/JsonConfigurator.Interop.dll")
$f=[JsonConfigurator.Interop.NativeDocument]::new()
$d=[JsonConfigurator.Interop.NativeDocument]::new()
$plan=[JsonConfigurator.Interop.NativeDocument]::new()
$file=[IO.Path]::GetTempFileName()
$out=[IO.Path]::GetTempFileName()
$schema=[IO.Path]::GetTempFileName()
function Test-Result($ok,$msg){if(!$ok){throw $msg}}
function Assert-Rejected([scriptblock]$op){try{& $op;throw 'Команда принята'}catch [FormatException]{}}
function Get-Grid { $d.Execute('tableView','') | ConvertFrom-Json }
function Invoke-Quick($kind,$action){$null=$d.Execute('tableQuick',(@{kind=$kind;action=$action}|ConvertTo-Json))}
try{
    $original=$f.Execute('init','{"а/~":[{"строка":"001","число":1.230000000000000000001},null],"другое":true}')
    $null=$f.Execute('selectRow','0')
    $null=$f.Execute('quick','{"parent":"","action":"duplicate"}')
    Test-Result ($f.Execute('read','/а~1~0 (копия)') -ceq $f.Execute('read','/а~1~0')) 'Ключ объекта'
    $null=$f.Execute('quick','{"parent":"","action":"up"}')
    Test-Result ($f.Execute('read','').IndexOf('(копия)') -lt $f.Execute('read','').IndexOf('"а/~"')) 'Порядок объекта'
    $null=$f.Execute('undo','')
    $null=$f.Execute('undo','')
    Test-Result ($f.Execute('read','') -ceq $original -and $f.Execute('selectedRow','') -eq '0') 'Откат объекта'
    Assert-Rejected {$f.Execute('quick','{"parent":"","action":"up"}')}
    Test-Result ($f.Execute('canRedo','') -eq '1') 'Ошибка сбросила повтор'
    $null=$f.Execute('redo','')
    Test-Result ($f.Execute('selectedRow','') -eq '1') 'Повтор выделения'
    $null=$f.Execute('selectRow','0')
    $null=$f.Execute('quick','{"parent":"/а~1~0","action":"duplicate"}')
    Test-Result ($f.Execute('canRedo','') -eq '') 'Новая ветка'
    $null=$f.Execute('quick','{"parent":"/а~1~0","action":"down"}')
    Test-Result ($f.Execute('read','/а~1~0/2/число') -ceq '1.230000000000000000001' -and $f.Execute('read','/а~1~0/2/строка') -ceq '"001"') 'Потеря типов'
    $null=$f.Execute('undo','')
    $null=$plan.Execute('formPreset',"$dir/Presets/InspectionPlan.json")
    [IO.File]::WriteAllText($file,'{"sections":[{"code":"A","title":"Контроль","tasks":[{"property":"Код","mode":"Заполнено"}]}]}')
    $null=$plan.Execute('formOpen',$file)
    $null=$plan.Execute('tableView','')
    $null=$plan.Execute('tableQuick','{"kind":"group","action":"duplicate"}')
    Test-Result ($plan.Execute('read','/sections/1/code') -ceq '"A-1"') 'uniqueBy'
    $null=$plan.Execute('tableQuick','{"kind":"group","action":"duplicate"}')
    $null=$plan.Execute('validate','')
    # Проверяем уникальность числового поля строки и предел длины на внешней схеме.
    $custom=Get-Content "$dir/Presets/InspectionPlan.json" -Raw | ConvertFrom-Json -AsHashtable
    $tasks=$custom['$defs'].section.properties.tasks
    $tasks['x-ui']=@{uniqueBy=@{path='/ordinal';message='Повтор номера'}}
    $tasks['maxItems']=2
    $custom['$defs'].test.properties['ordinal']=@{type='integer';minimum=10;maximum=11}
    [IO.File]::WriteAllText($schema,($custom|ConvertTo-Json -Depth 60))
    [IO.File]::WriteAllText($file,'{"sections":[{"code":"A","title":"Контроль","tasks":[{"property":"Код","mode":"Заполнено","ordinal":10}]}]}')
    $numeric=[JsonConfigurator.Interop.NativeDocument]::new()
    try{
        $null=$numeric.Execute('formPreset',$schema)
        $null=$numeric.Execute('formOpen',$file)
        $null=$numeric.Execute('tableView','')
        $null=$numeric.Execute('tableMove','{"action":"row","index":0}')
        $null=$numeric.Execute('tableQuick','{"kind":"row","action":"duplicate"}')
        Test-Result ($numeric.Execute('read','/sections/0/tasks/1/ordinal') -ceq '11') 'Числовой ключ строки'
        Assert-Rejected {$numeric.Execute('tableQuick','{"kind":"row","action":"duplicate"}')}
        $null=$numeric.Execute('undo','')
        Test-Result (($numeric.Execute('tableView','')|ConvertFrom-Json).items.Count -eq 1) 'Отказ без изменения истории'
    }finally{$numeric.Dispose()}
    if($AuditFile){
        $null=$d.Execute('formPreset',"$dir/Presets/ParameterAudit.json")
        $json=[IO.File]::ReadAllText($AuditFile)
        $data=[Text.Json.Nodes.JsonNode]::Parse($json)
        $data['groups'][0]['parameters'][0]['unknown']=[Text.Json.Nodes.JsonNode]::Parse('{"поле/~":[null,true,"001",3.25]}')
        [IO.File]::WriteAllText($file,$data.ToJsonString())
        $null=$d.Execute('formOpen',$file)
        $v=Get-Grid
        Test-Result ($v.navigation.Count -eq 47) 'КР'
        $original=$d.Execute('read','')
        $item=$d.Execute('read','/groups/0/parameters/0')
        $null=$d.Execute('tableMove','{"action":"row","index":0}')
        Invoke-Quick group duplicate
        $v=Get-Grid
        Test-Result ($v.group -eq 1 -and $v.row -eq 0 -and $v.navigation.Count -eq 48) 'Позиция группы'
        Test-Result ($d.Execute('read','/groups/1/parameters/0') -ceq $item) 'GUID или неизвестные поля'
        Invoke-Quick group down
        Test-Result ((Get-Grid).group -eq 2) 'Вниз'
        $null=$d.Execute('undo','')
        $null=$d.Execute('undo','')
        Test-Result ($d.Execute('read','') -ceq $original -and (Get-Grid).group -eq 0 -and $d.Execute('modified','') -eq '') 'Возврат к КР'
        $null=$d.Execute('redo','')
        $null=$d.Execute('redo','')
        Test-Result ((Get-Grid).group -eq 2 -and $d.Execute('canRedo','') -eq '') 'Повтор группы'
        $null=$d.Execute('tableMove','{"action":"sort","index":0}')
        Assert-Rejected {Invoke-Quick row down}
        Invoke-Quick row duplicate
        $v=Get-Grid
        Test-Result ($v.sort -eq -1 -and $v.row -eq 1) 'Копия после сортировки'
        Invoke-Quick row down
        Test-Result ($d.Execute('read','/groups/2/parameters/2') -ceq $item) 'Перемещение строки'
        $null=$d.Execute('undo','')
        Test-Result ((Get-Grid).row -eq 1) 'Отмена строки'
        $null=$d.Execute('redo','')
        Test-Result ((Get-Grid).row -eq 2) 'Повтор строки'
        foreach($i in 1..3){$null=$d.Execute('tableMove','{"action":"sort","index":0}')}
        Test-Result ((Get-Grid).sort -eq -1) 'Сброс сортировки'
        $null=$d.Execute('save',$out)
        $null=$d.Execute('formOpen',$out)
        Test-Result ($d.Execute('read','/groups/2/parameters/2') -ceq $item) 'Повторное открытие'
        $null=$d.Execute('tableView','')
        Invoke-Quick group duplicate
        $null=$d.Execute('undo','')
        $null=$d.Execute('formInput','{"values":{"/groups/0/name":"Изменено"}}')
        Test-Result ($d.Execute('canRedo','') -eq '') 'Повтор в черновике'
        $null=$d.Execute('tableCancel','')
        Test-Result ($d.Execute('canRedo','') -eq '1') 'Сброс черновика'
        Invoke-Quick group down
        Test-Result ($d.Execute('canRedo','') -eq '') 'Повтор после новой правки'
    }
    Test-Result ($f.Execute('canRedo','') -eq '1') 'Влияние другого сеанса'
    $null=$f.Execute('edit','{"action":"node","parent":"/а~1~0/0","index":0,"kind":"Строка","name":"строка","value":"002"}')
    Test-Result ($f.Execute('read','/а~1~0/0/строка') -ceq '"002"') 'Правка ключа после копирования'
    $null=$f.Execute('init','[]')
    foreach($n in 1..33){$null=$f.Execute('patch','[{"op":"add","path":"/-","value":false}]')}
    foreach($n in 1..30){$null=$f.Execute('undo','')}
    Assert-Rejected {$f.Execute('undo','')}
    foreach($n in 1..30){$null=$f.Execute('redo','')}
    Assert-Rejected {$f.Execute('redo','')}
    "Quick edit $Configuration OK"
}finally{
    $f.Dispose();$d.Dispose();$plan.Dispose()
    foreach($p in $file,$out,$schema){[IO.File]::Delete($p)}
}