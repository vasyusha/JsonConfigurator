# Настройки в изолированном каталоге. Реальные документы и пользовательский профиль не меняются.
param([ValidateSet('Debug','Release')]$Configuration='Debug')
$ErrorActionPreference='Stop'
$dir=(Resolve-Path "$PSScriptRoot/../JsonConfigurator.UI/bin/x64/$Configuration/net10.0-windows").Path
[void][Reflection.Assembly]::LoadFrom("$dir/JsonConfigurator.Interop.dll")
$temp=[IO.Directory]::CreateTempSubdirectory().FullName
$file=Join-Path $temp 'JsonConfigurator/layouts-v1.json'
function New-Editor($name){
    $session=[JsonConfigurator.Interop.NativeDocument]::new()
    $null=$session.Execute('workspace',(@{directory="$dir/Presets";slot=$name;settings=$temp}|ConvertTo-Json))
    if($name -eq 'free'){$null=$session.Execute('init','{}')}
    else{$null=$session.Execute('formPreset',"$dir/Presets/$name.json")}
    return $session
}
function Assert-Layout($ok,$msg){if(!$ok){throw $msg}}
$a=New-Editor ParameterAudit
$b=New-Editor InspectionPlan
$c=New-Editor free
$s=New-Editor Export
try{
    $null=$a.Execute('formInput','{"values":{"/name":"Черновик"}}')
    $before=$a.Execute('tableView','')|ConvertFrom-Json
    $null=$a.Execute('layoutSave','{"shown":false,"height":222,"scope":"tableRow","panels":[200,400,300],"columns":{"0":{"widths":[-1],"order":[0]}}}')
    $null=$s.Execute('layoutSave','{"panels":[700,350]}')
    $null=$c.Execute('layoutSave','{"shown":true,"height":0.45,"fields":[110,220],"scope":"1"}')
    $view=$a.Execute('layoutLoad','')|ConvertFrom-Json
    Assert-Layout (!$view.shown -and $view.height -eq 222 -and !$view.columns.'0') 'Проверка размеров'
    $after=$a.Execute('tableView','')|ConvertFrom-Json
    Assert-Layout ($after.staged -and $after.preview -ceq $before.preview -and $after.preferredScope -eq 'tableRow') 'Черновик или область'
    Assert-Layout (($b.Execute('layoutLoad','')|ConvertFrom-Json).shown) 'Изоляция схем'
    $null=$a.Execute('layoutReset','')
    Assert-Layout (($c.Execute('layoutLoad','')|ConvertFrom-Json).height -eq 0.45) 'Свободный режим'
    Assert-Layout (($s.Execute('layoutLoad','')|ConvertFrom-Json).panels[1] -eq 350) 'Простая форма'
    Assert-Layout (![IO.File]::ReadAllText($file).Contains('Черновик')) 'Утечка данных'
    [IO.File]::WriteAllText($file,'{')
    Assert-Layout (($a.Execute('layoutLoad','')|ConvertFrom-Json).height -eq 180) 'Повреждённые настройки'
    $null=$a.Execute('layoutSave','{"height":-1,"panels":[0,1]}')
    $view=$a.Execute('layoutLoad','')|ConvertFrom-Json
    Assert-Layout ($view.height -eq 90 -and !$view.panels.Count) 'Защита диапазона'
    "Layout $Configuration OK"
}finally{
    foreach($session in $a,$b,$c,$s){$session.Dispose()}
    [IO.File]::Delete($file)
    if([IO.Directory]::Exists("$temp/JsonConfigurator")){[IO.Directory]::Delete("$temp/JsonConfigurator")}
    [IO.Directory]::Delete($temp)
}