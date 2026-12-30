# Профиль 1.3. Файлы в Presets и исходную конфигурацию не изменяем.
param([ValidateSet('Debug','Release')]$Configuration='Debug',[string]$AuditFile)
$ErrorActionPreference='Stop'
$folder=Join-Path $PSScriptRoot "../JsonConfigurator.UI/bin/x64/$Configuration/net10.0-windows"
[Reflection.Assembly]::LoadFrom((Resolve-Path "$folder/JsonConfigurator.Interop.dll").Path) | Out-Null
$schema=(Resolve-Path "$PSScriptRoot/../docs/Shipments.1.3.json").Path
$source=Get-Content $schema -Raw
$temp=New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString()))
$file=Join-Path $temp.FullName 'данные.json'
$alt=Join-Path $temp.FullName 'другой.json'
$bad=Join-Path $temp.FullName 'ошибка.json'
$out=Join-Path $temp.FullName 'проверка.json'
$d=[JsonConfigurator.Interop.NativeDocument]::new()
$probe=[JsonConfigurator.Interop.NativeDocument]::new()
function Reject-Edit($cmd,$arg) {
    try { $null=$d.Execute($cmd,$arg) } catch [FormatException] {return}
    throw "Не отклонено $cmd $arg"
}
try {
    foreach ($broken in @(
        $source.Replace('"undo"','"script"'),
        $source.Replace('#/$defs/item','#/$defs/missing'),
        $source.Replace('#/$defs/item','#/$defs/batch'),
        $source.Replace('"/sku~1~0"','"/absent"'),
        $source.Replace('"navigationItem",','"root",'),
        $source.Replace('"uniqueBy"', '"unknown"'),
        $source.Replace('"type": "integer"', '"type": "bad"')
    )) {
        Set-Content $bad $broken
        Reject-Edit formPreset $bad
    }
    $null=$d.Execute('formPreset',$schema)
    $null=$probe.Execute('probe',$bad)
    $found=$probe.Execute('matches',"$folder/Presets")|ConvertFrom-Json
    if (($found.kind -join ',') -ne 'free'){throw 'Схема принята за конфигурацию'}
    $onlyFree=$probe.Execute('matches',(Join-Path $temp.FullName 'нет каталога')) | ConvertFrom-Json
    if ($onlyFree.kind -ne 'free'){throw 'Без каталога должен работать свободный режим'}
    $null=$d.Execute('formEdit','{"values":{},"action":"add","path":"/batches"}')
    Reject-Edit save $out
    if (Test-Path $out) {throw 'Черновик записан'}
    $data='{"batches":[{"code":"01","locations":["Город"],"lines":[{"sku/~":"001","qty":"auto","urgent":false}]}],"extra":1.230000000000000000001}'
    Set-Content $file $data
    Set-Content $alt ($source.Replace('example.shipments','example.second'))
    $null=$probe.Execute('probe',$file)
    $second=Join-Path $temp.FullName 'партии.JSON'
    Copy-Item -LiteralPath $schema -Destination $second
    $matches=$probe.Execute('matches',$temp.FullName) | ConvertFrom-Json
    if (($matches.kind -join ',') -ne 'form,form,free') {throw 'Выбор пресетов'}
    Set-Content $file '{"groups":[]}'
    $d.Dispose()
    $d=[JsonConfigurator.Interop.NativeDocument]::new()
    $null=$d.Execute('formPreset',$schema)
    $d.OpenFormFrom($probe,$file)
    $null=$probe.Execute('probe',$file)
    if ((($probe.Execute('matches',$temp.FullName)|ConvertFrom-Json).kind -join ',') -ne 'free'){throw 'Ложное распознавание'}
    foreach ($pair in @(
        @('{"scope":"root","path":"/batches"}','/batches'),
        @('{"scope":"current","current":"/batches/0","path":"/code"}','/batches/0/code'),
        @('{"scope":"parent","current":"/batches/0/lines","path":"/code"}','/batches/0/code'),
        @('{"scope":"navigationItem","group":0,"path":"/lines"}','/batches/0/lines'),
        @('{"scope":"tableRow","group":0,"table":"goods","row":0,"path":"/sku~1~0"}','/batches/0/lines/0/sku~1~0')
    )) {
        $binding=$d.Execute('formResolve',$pair[0])|ConvertFrom-Json
        if (!$binding.present -or $binding.pointer -cne $pair[1]) {throw 'Контекст'}
    }
    Reject-Edit formResolve '{"scope":"navigationItem","group":9}'
    $null=$d.Execute('formInput','{"values":{"/batches/0/locations":"\"Москва\"","/batches/0/lines/0/qty":"2"}}')
    $convert='{"action":"convert","path":"/batches/0/locations","values":{}}'
    $null=$d.Execute('formEdit',$convert)
    if ($d.Execute('read','/batches/0/locations/0') -cne '"Москва"') { throw 'Преобразование в массив' }
    $null=$d.Execute('formInput','{"values":{"/batches/0/locations":"[\"A\",\"B\"]"}}')
    Reject-Edit formEdit $convert
    $null=$d.Execute('undo','')
    $null=$d.Execute('formEdit',$convert)
    $null=$d.Execute('save',$out)
    $before=Get-Content $out -Raw
    if ($before -notmatch '1\.230000000000000000001' -or ($before|ConvertFrom-Json).batches[0].locations -cne 'Москва') {throw 'Тип или точность'}
    $null=$d.Execute('formEdit','{"values":{"/batches/0/lines/0/urgent":"true"}}')
    Reject-Edit validate ''
    $null=$d.Execute('formEdit','{"values":{},"action":"enable","path":"/batches/0/lines/0/note"}')
    $null=$d.Execute('formInput','{"values":{"/batches/0/lines/0/note":"ok"}}')
    $null=$d.Execute('validate','')
    $null=$d.Execute('formInput','{"values":{"/batches/0/lines/0/urgent":"false"}}')
    Reject-Edit validate ''
    $null=$d.Execute('formOpen',$out)
    $null=$d.Execute('formInput','{"values":{"/batches/0/lines/0/qty":"false"}}')
    Reject-Edit save $out
    if ((Get-Content $out -Raw) -cne $before) {throw 'Перезапись'}
    $null=$d.Execute('formOpen',$out)
    Set-Content $file '{"batches":[{"code":"01","locations":"A","lines":[{"sku/~":"1","qty":1,"urgent":false}]},{"code":"02","zones":[1],"lines":[{"sku/~":"2","qty":2,"urgent":false}]}]}'
    $null=$d.Execute('formOpen',$file)
    $r=$d.Execute('formInput','{"values":{"/batches/1/code":"01"}}')|ConvertFrom-Json
    if (($r.rows[0].issues.path -join ',') -ne '/batches/0/code,/batches/1/code') {throw 'uniqueBy'}
    Reject-Edit validate ''
    $null=$d.Execute('undo','')
    $null=$d.Execute('formEdit','{"values":{},"action":"disable","path":"/batches/0/locations"}')
    if (($d.Execute('view','')|ConvertFrom-Json)[0].issues[0].target -ne '/batches/0/locations') {throw 'anyPresent'}
    Reject-Edit validate ''
    $d.Dispose()
    $d=[JsonConfigurator.Interop.NativeDocument]::new()
    $audit=Get-Content "$folder/Presets/ParameterAudit.json" -Raw | ConvertFrom-Json -AsHashtable
    $audit['x-ui']=@{
        version='1.3';editor='tableInspector';id='test.audit'
        navigation=@{source=@{scope='root';path='/groups'};key='/id';title='/name';search=@('/id','/name')}
        tables=@('parameters','filters' | ForEach-Object {
            @{id=$_;title=$_;source=@{scope='navigationItem';path="/$_"};columns=@(@{field='/name';label='Параметр'},@{field='/op';label='Операция'})}
        })
    }
    $audit.'$defs'.group['x-ui'].anyPresent=@{paths=@('/category','/filters');target='/category';message='Укажите категорию или фильтр'}
    $audit.properties.groups['x-ui'].uniqueBy=@{path='/id';message='Повтор ID'}
    $audit | ConvertTo-Json -Depth 60 | Set-Content $alt
    $null=$d.Execute('formPreset',$alt)
    $null=$d.Execute('formEdit','{"action":"add","path":"/groups","values":{}}')
    Reject-Edit validate ''
    if ($AuditFile) {
        Copy-Item -LiteralPath $AuditFile -Destination $file -Force
        $opened=$d.Execute('formOpen',$file)
        $null=$d.Execute('validate','')
        $ptr=$d.Execute('formResolve','{"scope":"tableRow","group":0,"table":"parameters","row":0,"path":"/name"}')|ConvertFrom-Json
        if (!$ptr.present -or $ptr.pointer -ne '/groups/0/parameters/0/name') {throw 'Привязка аудита'}
        $null=$d.Execute('save',$out)
        if ($d.Execute('formOpen',$out) -cne $opened -or ![System.Text.Json.Nodes.JsonNode]::DeepEquals(
            [System.Text.Json.Nodes.JsonNode]::Parse([IO.File]::ReadAllText($file)),
            [System.Text.Json.Nodes.JsonNode]::Parse([IO.File]::ReadAllText($out)))) {throw 'Изменение КР'}
        "КР 1.3, групп $(($opened|ConvertFrom-Json).groups.Count)"
    }
    "Profile 1.3 $Configuration OK"
} finally {
    $probe.Dispose()
    $d.Dispose()
    foreach ($path in @($file,$bad,$alt,$out,(Join-Path $temp.FullName 'партии.JSON'))) {if(Test-Path -LiteralPath $path){Remove-Item -LiteralPath $path}}
    Remove-Item -LiteralPath $temp.FullName
}
