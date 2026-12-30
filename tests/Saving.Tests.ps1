# Все изменения и конфликты воспроизводятся только во временной папке.
param([ValidateSet('Debug','Release')]$Configuration='Debug',[string]$AuditFile)
$ErrorActionPreference='Stop'
$dir=(Resolve-Path "$PSScriptRoot/../JsonConfigurator.UI/bin/x64/$Configuration/net10.0-windows").Path
[void][Reflection.Assembly]::LoadFrom("$dir/JsonConfigurator.Interop.dll")
$folder=[IO.Directory]::CreateTempSubdirectory().FullName
$file=Join-Path $folder 'Конфигурация КР.json'
$copy=Join-Path $folder 'Копия.json'
$schema=Join-Path $folder 'Схема.json'
$other=Join-Path $folder 'Другая.json'
$presets=[IO.Directory]::CreateDirectory((Join-Path $folder 'Presets')).FullName
$free=[JsonConfigurator.Interop.NativeDocument]::new()
$audit=[JsonConfigurator.Interop.NativeDocument]::new()
$probe=[JsonConfigurator.Interop.NativeDocument]::new()
function Assert-Result($ok,$msg){if(!$ok){throw $msg}}
function Assert-Blocked([scriptblock]$operation,$message){
    try{& $operation;throw "Ожидался отказ — $message"}catch [FormatException]{
        if($_.Exception.Message -notlike "*$message*"){throw}
    }
}
try {
    Copy-Item "$dir/Presets/ParameterAudit.json" $schema
    Copy-Item "$dir/Presets/InspectionPlan.json" $other
    $null=$free.Execute('workspace',(@{slot='free';directory=$presets}|ConvertTo-Json))
    $null=$audit.Execute('workspace',(@{slot='audit';directory=$presets}|ConvertTo-Json))
    $null=$audit.Execute('formPreset',$schema)
    $null=$free.Execute('init','{}')
    Assert-Result ($free.Execute('saveTarget','') -eq '') 'Запрос нового пути'
    Assert-Blocked {$free.Execute('saveTarget','pending')} 'инспектор'
    Assert-Blocked {$free.Execute('save',$schema.ToUpperInvariant())} 'пресет'
    Assert-Blocked {$free.Execute('save',$other)} 'пресет'
    Assert-Blocked {$free.Execute('save',"$presets/Новый.json")} 'пресет'
    $null=$free.Execute('patch','[{"op":"add","path":"/код","value":"001"}]')
    $null=$free.Execute('save',$file)
    $null=$free.Execute('patch','[{"op":"replace","path":"/код","value":"002"}]')
    $null=$free.Execute('save',$copy)
    $null=$free.Execute('undo','')
    Assert-Result ($free.Execute('path','') -ceq $copy -and $free.Execute('modified','') -eq '1') 'Отмена после смены пути'
    $null=$free.Execute('save','')
    Assert-Result ([IO.File]::ReadAllText($copy).Contains('001')) 'Сохранение на месте'
    $null=$free.Execute('newFree','array')
    $null=$free.Execute('undo','')
    Assert-Result ($free.Execute('modified','') -eq '' -and $free.Execute('path','') -ceq $copy) 'Привязка при возврате'
    $null=$free.Execute('patch','[{"op":"replace","path":"/код","value":"003"}]')
    $bytes=[IO.File]::ReadAllText($copy)
    $lock=[IO.File]::Open($copy,'Open','Read','None')
    try{Assert-Blocked {$free.Execute('save','')} 'файл'}finally{$lock.Dispose()}
    Assert-Result ([IO.File]::ReadAllText($copy) -ceq $bytes) 'Исходник после блокировки'
    # Ошибка именно при замене, когда временный файл уже записан.
    [IO.File]::SetAttributes($copy,[IO.FileAttributes]::ReadOnly)
    try { Assert-Blocked {$free.Execute('save','')} 'записи' }
    finally { [IO.File]::SetAttributes($copy,[IO.FileAttributes]::Normal) }
    Assert-Result ([IO.File]::ReadAllText($copy) -ceq $bytes -and $free.Execute('read','/код') -ceq '"003"') 'Сбой подмены'
    Assert-Result (!(Get-ChildItem $folder -Filter '*.tmp')) 'Не убрана временная копия'
    Assert-Blocked {$free.Execute('save',"$folder/нет/копия.json")} 'временный'
    Assert-Result ($free.Execute('path','') -ceq $copy -and $free.Execute('modified','') -eq '1') 'Сбой записи'
    [IO.File]::Delete($copy)
    Assert-Blocked {$free.Execute('save','')} 'удалён'
    Assert-Result (![IO.File]::Exists($copy)) 'Файл воссоздан'
    $null=$probe.Execute('probe',$file)
    [IO.File]::AppendAllText($file,' ')
    $free.OpenFreeFrom($probe,$file)
    Assert-Blocked {$free.Execute('save','')} 'изменён'
    $null=$free.Execute('newFree','object')
    if($AuditFile){
        Copy-Item -LiteralPath $AuditFile -Destination $file -Force
        $null=$probe.Execute('probe',$file)
        $audit.OpenFormFrom($probe,$file)
        $null=$probe.Execute('probe',$file.ToUpperInvariant())
        Assert-Blocked {$free.OpenFreeFrom($probe,$file.ToUpperInvariant())} 'другом режиме'
        Assert-Result ($free.Execute('path','') -eq '') 'Сменился путь при конфликте'
        $null=$audit.Execute('formInput','{"values":{"/groups/0/name":"Правка КР"}}')
        Assert-Blocked {$audit.Execute('saveTarget','')} 'инспектор'
        $null=$audit.Execute('tableApply','')
        $outside=[IO.File]::ReadAllText($file)+" "
        [IO.File]::WriteAllText($file,$outside)
        Assert-Blocked {$audit.Execute('save',$file.ToUpperInvariant())} 'изменён'
        Assert-Result ([IO.File]::ReadAllText($file) -ceq $outside -and $audit.Execute('modified','') -eq '1') 'Конфликт КР'
        $null=$audit.Execute('save',$copy)
        $null=$audit.Execute('formOpen',$copy)
        Assert-Result ($audit.Execute('read','/groups/0/name') -ceq '"Правка КР"' -and ($audit.Execute('read','')|ConvertFrom-Json).groups.Count -eq 47) 'Повторное открытие КР'
    }
    Assert-Result (!(Get-ChildItem $folder -Filter '*.tmp')) 'Остался временный файл'
    "Saving $Configuration OK"
} finally {
    $free.Dispose();$audit.Dispose();$probe.Dispose()
    foreach($p in $file,$copy,$schema,$other){[IO.File]::Delete($p)}
    [IO.Directory]::Delete($presets)
    [IO.Directory]::Delete($folder)
}