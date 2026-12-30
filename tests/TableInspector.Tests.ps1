# Транзакции и адреса tableInspector проверяются через тот же мост, что и WPF.
param([ValidateSet('Debug','Release')]$Configuration='Debug',[string]$AuditFile)
$ErrorActionPreference='Stop'
$folder=Join-Path $PSScriptRoot "../JsonConfigurator.UI/bin/x64/$Configuration/net10.0-windows"
[Reflection.Assembly]::LoadFrom((Resolve-Path "$folder/JsonConfigurator.Interop.dll").Path)|Out-Null
$schema=(Resolve-Path "$folder/Presets/InspectionPlan.json").Path
$file=[IO.Path]::GetTempFileName()
$alt=[IO.Path]::GetTempFileName()
$d=[JsonConfigurator.Interop.NativeDocument]::new()
function Read-Grid($command='tableView',$body='') { $d.Execute($command,$body) | ConvertFrom-Json -Depth 64 }
function Send-Grid($command,$body='') { $null=$d.Execute($command,$body) }
function Reject-Grid($command,$body='') {
    try { Send-Grid $command $body } catch [FormatException] {return}
    throw "Не отклонено $command $body"
}
function Add-Section($n,$title) {
    $null=Read-Grid tableBegin '{"kind":"group"}'
    Send-Grid formInput (@{values=@{"/sections/$n/code"="0$n";"/sections/$n/title"=$title}}|ConvertTo-Json)
    Send-Grid tableApply
}
function Add-Task($label) {
    $draft=Read-Grid tableBegin '{"kind":"row"}'
    $pointer=$draft.dialog.path + '/property'
    Send-Grid formInput (@{values=@{$pointer=$label}}|ConvertTo-Json)
    Send-Grid tableApply
}
try {
    Send-Grid formPreset $schema
    $v=Read-Grid
    if ($d.Execute('formLayout','') -ne 'tableInspector' -or $v.canRow -or !$v.canGroup) {throw 'Пустая форма'}
    Reject-Grid tableBegin '{"kind":"row"}'
    $null=Read-Grid tableBegin '{"kind":"group"}'
    Reject-Grid tableApply
    Reject-Grid formEdit '{"action":"remove","path":"/sections/0","values":{}}'
    Send-Grid formInput '{"values":{"/sections/0/title":"Отказ"}}'
    Reject-Grid save $file
    Send-Grid tableCancel
    if ($d.Execute('canUndo','') -or (Read-Grid).group -ne -1) {throw 'Отмена создания'}
    Add-Section 0 'Стены'
    $v=Read-Grid
    if ($v.group -ne 0 -or $v.columns.Count -ne 3 -or $v.tabs.Count -ne 2) {throw 'Описание таблицы'}
    $null=Read-Grid tableBegin '{"kind":"collection","collection":0}'
    Send-Grid formInput '{"values":{"/sections/0/tags/0":"Блок"}}'
    Send-Grid tableApply
    if ((Read-Grid).collections[0].chips[0] -cne 'Блок') {throw 'Категория'}
    $v=Read-Grid tableMove '{"action":"chip","collection":0,"index":0}'
    if ($v.fields[0].path -ne '/sections/0/tags/0') {throw 'Инспектор элемента'}
    $v=Read-Grid formInput '{"values":{"/sections/0/tags/0":"Блок 2"},"tableView":true}'
    if ($v.collections[0].chips[0] -ne 'Блок 2') {throw 'Изменение категории'}
    Send-Grid tableRemove '{"kind":"collection","collection":0,"index":0}'
    if ($d.Execute('read','/sections/0') -match '"tags"') {throw 'Пустая коллекция'}
    Send-Grid undo
    Add-Task 'Я'
    Add-Task 'А'
    $before=$d.Execute('read','')
    $v=Read-Grid tableMove '{"action":"sort","index":0}'
    if ($v.items[0].index -ne 1 -or $d.Execute('read','') -cne $before) {throw 'Сортировка'}
    $v=Read-Grid tableMove '{"action":"row","index":1}'
    $v=Read-Grid tableMove '{"action":"scope","text":"tableRow"}'
    if (($v.preview|ConvertFrom-Json).property -cne 'А') {throw 'Область строки'}
    Send-Grid tableRemove '{"kind":"row"}'
    if ((Read-Grid).row -ne 0) {throw 'Позиция после удаления'}
    Send-Grid undo
    if ((Read-Grid).row -ne 1 -or $d.Execute('read','') -cne $before) {throw 'Позиция отмены'}
    $null=Read-Grid tableMove '{"action":"tab","index":1}'
    Add-Task 'Фильтр'
    $saved=$d.Execute('read','')
    Send-Grid undo
    if ($d.Execute('read','') -cne $before) {throw 'Диалог должен давать ровно один шаг отмены'}
    Add-Task 'Фильтр'
    Send-Grid formInput '{"values":{"/sections/0/criteria/0/property":""}}'
    Add-Section 1 'Двери'
    $v=Read-Grid tableMove '{"action":"search","text":"ДВЕРИ"}'
    if ($v.navigation.Count -ne 1 -or $v.group -ne 1) {throw 'Поиск'}
    $err=$v.summary.issues|Where-Object path -eq '/sections/0/criteria/0/property'
    if (!$err) {throw 'Ошибка скрытой строки'}
    $v=Read-Grid tableMove (@{action='issue';path=$err.target}|ConvertTo-Json)
    if ($v.group -ne 0 -or $v.tab -ne 1 -or $v.row -ne 0 -or $v.search -or $v.fields.path -notcontains $err.target) {throw 'Переход по ошибке'}
    $v=Read-Grid tableFeedback '{"values":{"/sections/0/criteria/0/property":"Тест"}}'
    Send-Grid formInput '{"values":{"/sections/0/criteria/0/property":"Фильтр"}}'
    $null=Read-Grid tableMove '{"action":"group","index":1}'
    Send-Grid tableRemove '{"kind":"group"}'
    if ($d.Execute('read','') -cne $saved) {throw 'Удаление группы'}
    Send-Grid save $file
    Send-Grid undo
    if ((Read-Grid).group -ne 1) {throw 'Отмена удаления группы'}
    $d.Dispose()
    $d=[JsonConfigurator.Interop.NativeDocument]::new()
    Set-Content $alt ((Get-Content $schema -Raw).Replace('"live"','"explicit"'))
    Send-Grid formPreset $alt
    Send-Grid formOpen $file
    $null=Read-Grid
    Send-Grid formInput '{"values":{"/sections/0/title":"Заменено"}}'
    if (!(Read-Grid).staged -or $d.Execute('read','') -cne $saved) {throw 'Ранняя публикация'}
    Reject-Grid tableMove '{"action":"document"}'
    Send-Grid tableCancel
    if ((Read-Grid).staged) {throw 'Сброс'}
    Send-Grid formInput '{"values":{"/sections/0/title":"Новое"}}'
    Send-Grid tableApply
    if ($d.Execute('read','/sections/0/title') -cne '"Новое"') {throw 'Применить'}
    Send-Grid undo
    if ($d.Execute('read','') -cne $saved) {throw 'Откат инспектора'}
    if ($AuditFile) {
        $d.Dispose()
        $d=[JsonConfigurator.Interop.NativeDocument]::new()
        $audit=Get-Content "$folder/Presets/ParameterAudit.json" -Raw | ConvertFrom-Json -AsHashtable
        $audit['x-ui']=@{version='1.3';editor='tableInspector';id='test.grid'
            navigation=@{source=@{scope='root';path='/groups'};key='/id';title='/name'}
            tables=@('parameters','filters'|ForEach-Object {
                @{id=$_;title=$_;source=@{scope='navigationItem';path="/$_"};columns=@(@{field='/name';label='Параметр'},@{field='/op';label='Операция'})}
            })
        }
        $audit|ConvertTo-Json -Depth 64|Set-Content $alt
        Copy-Item -LiteralPath $AuditFile -Destination $file -Force
        Send-Grid formPreset $alt
        Send-Grid formOpen $file
        $source=Get-Content $file -Raw|ConvertFrom-Json
        $v=Read-Grid
        if ($v.navigation.Count -ne $source.groups.Count -or $v.items.Count -ne $source.groups[0].parameters.Count) {throw 'КР'}
        $v=Read-Grid tableMove '{"action":"tab","index":1}'
        if ($v.items.Count -ne @($source.groups[0].filters).Count) {throw 'Фильтры КР'}
        "КР — $($v.navigation.Count) групп"
    }
    "TableInspector $Configuration OK"
} finally {
    $d.Dispose()
    Remove-Item -LiteralPath $file
    Remove-Item -LiteralPath $alt
}
