# Запуск отдельным pwsh -STA. Реальное окно размещается вне экрана, данные только во временной папке.
param([ValidateSet('Debug','Release')][string]$Configuration='Debug',[Parameter(Mandatory)][string]$AuditFile,[string]$Package)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName PresentationFramework
$dir=if($Package){(Resolve-Path -LiteralPath $Package).Path}else{(Resolve-Path "$PSScriptRoot/../JsonConfigurator.UI/bin/x64/$Configuration/net10.0-windows").Path}
$settings=[IO.Directory]::CreateTempSubdirectory().FullName
[AppContext]::SetData('JsonConfigurator.SettingsRoot',$settings)
[AppContext]::SetData('APP_CONTEXT_BASE_DIRECTORY',"$dir\")
$a=[Reflection.Assembly]::LoadFrom("$dir/JsonConfigurator.dll")
[Windows.Application].GetFields([Reflection.BindingFlags]'Static,NonPublic') | Where-Object Name -Match 'resourceAssembly' | ForEach-Object {$_.SetValue($null,$a)}
$app=[JsonConfigurator.UI.App]::new()
$app.InitializeComponent()
$flags=[Reflection.BindingFlags]'Instance,NonPublic'
function Read-Field($obj,$name){$obj.GetType().GetField($name,$flags).GetValue($obj)}
function Invoke-Editor($obj,$name,[object[]]$values=@()){$obj.GetType().GetMethod($name,$flags).Invoke($obj,$values)}
function Assert-State($ok,$msg){if(!$ok){throw $msg}}
$win=[JsonConfigurator.UI.MainWindow]::new()
$win.ShowInTaskbar=$false
$win.WindowStartupLocation='Manual'
$win.Left=-5000
$win.Width=940
$win.Height=665
$win.Show()
# Отмена затрагивает только диалоги тестового окна в этом потоке.
function Sync-Window{$win.UpdateLayout();$win.Dispatcher.Invoke([Action]{},[Windows.Threading.DispatcherPriority]::ApplicationIdle)}
function Switch-Editor($name){$win.FindName($name).RaiseEvent([Windows.RoutedEventArgs]::new([Windows.Controls.Button]::ClickEvent));Sync-Window}
Add-Type @"
using System;
using System.Runtime.InteropServices;
using System.Threading;
using System.Text;
public static class WorkspaceProbe {
    [DllImport("user32.dll")] static extern bool GetKeyboardState(byte[] state);
    [DllImport("user32.dll")] static extern bool SetKeyboardState(byte[] state);
    [DllImport("user32.dll")] static extern IntPtr GetWindow(IntPtr h,int cmd);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] static extern bool PostMessage(IntPtr h,int msg,IntPtr wp,IntPtr lp);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr h,StringBuilder s,int n);
    [DllImport("user32.dll")] static extern bool EnumThreadWindows(uint id,Visit v,IntPtr p);
    [DllImport("kernel32.dll")] static extern uint GetCurrentThreadId();
    delegate bool Visit(IntPtr h,IntPtr p);
    [DllImport("user32.dll")] static extern IntPtr GetDlgItem(IntPtr h,int id);
    static byte[] before=new byte[256];
    public static void Ctrl(bool on,bool shift){
        if(!on){ SetKeyboardState(before);return; }
        GetKeyboardState(before);
        var state=(byte[])before.Clone();
        state[17]=state[162]=128;
        if(shift)state[16]=state[160]=128;
        SetKeyboardState(state);
    }
    public static volatile string Last;
    public static IDisposable CancelDialogs(IntPtr owner){
        uint tid=GetCurrentThreadId();
        return new Timer(_=>EnumThreadWindows(tid,(h,p)=>{
            if(h==owner || !IsWindowVisible(h) || GetWindow(h,4)!=owner)return true;
            var text=new StringBuilder(512);
            GetWindowText(h,text,512);
            Last=text.ToString();
            if(GetDlgItem(h,7)!=IntPtr.Zero) PostMessage(h,273,new IntPtr(7),GetDlgItem(h,7));
            else PostMessage(h,16,IntPtr.Zero,IntPtr.Zero);
            return true;
        },IntPtr.Zero),null,150,150);
    }
}
"@
$guard=[WorkspaceProbe]::CancelDialogs([Windows.Interop.WindowInteropHelper]::new($win).Handle)
function Test-Key($key,$local=$false,$shift=$false,$noDialog=$false){
    [WorkspaceProbe]::Last=$null
    $argsKey=[Windows.Input.KeyEventArgs]::new([Windows.Input.Keyboard]::PrimaryDevice,[Windows.PresentationSource]::FromVisual($win),123,$key)
    $argsKey.RoutedEvent=[Windows.Input.Keyboard]::PreviewKeyDownEvent
    [WorkspaceProbe]::Ctrl($true,$shift)
    try{$win.RaiseEvent($argsKey)}finally{[WorkspaceProbe]::Ctrl($false,$false)}
    Assert-State ($argsKey.Handled -ne $local) "Ctrl+$key"
    if($noDialog){Assert-State ([string]::IsNullOrEmpty([WorkspaceProbe]::Last)) "Лишний диалог $([WorkspaceProbe]::Last) $($win.Title)";return}
    if($key -in 'O','S','N'){
        Assert-State (![string]::IsNullOrEmpty([WorkspaceProbe]::Last)) "Нет диалога Ctrl+$key"
    }
}
$folder=[IO.Directory]::CreateTempSubdirectory().FullName
$file=Join-Path $folder ('Проверка_'+('КР_'*32)+'.json')
$bad=Join-Path $folder 'Ошибка.json'
Copy-Item -LiteralPath $AuditFile -Destination $file
[IO.File]::WriteAllText($bad,'{')
try{
Sync-Window
$hostBox=$win.FindName('FormHost')
$audit=$hostBox.Content
$d=Read-Field $audit session
# Проверяем реальную заливку пустой области списка при блокировке инспектором.
$groups=$audit.FindName('Groups')
function Assert-GroupTheme {
    Sync-Window
    $bitmap=[Windows.Media.Imaging.RenderTargetBitmap]::new([int]$groups.ActualWidth,[int]$groups.ActualHeight,96,96,[Windows.Media.PixelFormats]::Pbgra32)
    $bitmap.Render($groups)
    $pixel=[byte[]]::new(4)
    $bitmap.CopyPixels([Windows.Int32Rect]::new(20,$bitmap.PixelHeight-12,1,1),$pixel,4,0)
    Assert-State ($pixel[3] -eq 0 -or ($pixel[0] -lt 100 -and $pixel[1] -lt 100 -and $pixel[2] -lt 100)) "Светлый фон списка групп BGRA $pixel"
}
$fixture=Join-Path $folder 'ФОП.txt'
try{
    [IO.File]::WriteAllText($fixture,"PARAM`t11111111-2222-3333-4444-555555555555`tТип материала`tTEXT`r`n",[Text.Encoding]::Unicode)
    $tiny=Join-Path $folder 'Группа.json'
    [IO.File]::WriteAllText($tiny,'{"name":"Тест","groups":[{"id":"1","name":"123","target":"instance","parameters":[{"name":"Марка","op":"filled","owner":"self"}],"filters":[{"name":"Марка","owner":"self","op":"equals","value":"А"}]}]}')
    $null=$d.Execute('formOpen',$tiny)
    $null=$d.Execute('sourceLoad',(@{id='sharedParameters';path=$fixture}|ConvertTo-Json))
    $null=$d.Execute('tableView','')
    $null=$d.Execute('tableMove','{"action":"tab","index":1}')
    $null=$d.Execute('tableMove','{"action":"row","index":0}')
    $rowPath='/groups/0/filters/0'
    Invoke-Editor $audit RefreshForm
    Assert-GroupTheme
    $null=$d.Execute('sourceApply',(@{path="$rowPath/name";index=0}|ConvertTo-Json))
    Invoke-Editor $audit RefreshForm
    Sync-Window
    Assert-State (!$groups.IsEnabled) 'Блокировка списка при изменении фильтра'
    Assert-GroupTheme
    $null=$d.Execute('tableCancel','')
    Invoke-Editor $audit RefreshForm
    Sync-Window
    Assert-State $groups.IsEnabled 'Разблокировка списка'
    Assert-GroupTheme
}finally{[IO.File]::Delete($fixture);if($tiny){[IO.File]::Delete($tiny)}}
$null=$d.Execute('formOpen',$file)
Invoke-Editor $audit RefreshForm
Sync-Window
$groups=$audit.FindName('Groups')
Assert-State ($groups.Items.Count -eq 47) 'КР'
function Invoke-Click($button){
    Assert-State ($button.IsEnabled -and $button.IsVisible) "Команда недоступна $($button.Name)"
    $button.RaiseEvent([Windows.RoutedEventArgs]::new([Windows.Controls.Button]::ClickEvent))
    Sync-Window
}
$records=$audit.FindName('Records')
$records.SelectedIndex=0
Sync-Window
Invoke-Click $audit.FindName('CopyGroup')
Assert-State ($groups.Items.Count -eq 48 -and $groups.SelectedValue -eq 1) 'Копия группы'
Invoke-Click $audit.FindName('GroupDown')
Assert-State ($groups.SelectedValue -eq 2) 'Группа вниз'
Test-Key Z
Test-Key Y
Assert-State ($groups.SelectedValue -eq 2 -and $records.SelectedValue -eq 0) 'Повтор с выделением'
Invoke-Click $audit.FindName('CopyRow')
Invoke-Click $audit.FindName('RowDown')
Assert-State ($records.SelectedValue -eq 2) 'Строка вниз'
Test-Key Z
Invoke-Click $audit.FindName('Forward')
Assert-State ($records.SelectedValue -eq 2) 'Повтор через панель'
foreach($n in 1..4){Test-Key Z}
Assert-State ($groups.Items.Count -eq 47 -and $groups.SelectedValue -eq 0 -and $records.SelectedValue -eq 0) 'Отмена цепочки'
$audit.FindName('SearchBox').Text='а'
$groups.SelectedIndex=1
Sync-Window
$index=$groups.SelectedValue
Assert-State ($null -ne $index) 'Выделение'
$preview=$audit.FindName('Preview')
$preview.ScrollToEnd()
Sync-Window
$offset=$preview.VerticalOffset
$search=$audit.FindName('SearchBox')
$null=$search.Focus()
$search.CaretIndex=1
$search.SelectedText='б'
Assert-State $search.CanUndo 'Локальная история'
Test-Key Z $true
$null=$search.Undo()
Test-Key Y $true
$null=$search.Redo()
Assert-State ($search.Text -eq 'аб' -and $groups.Items.Count -le 47) 'Локальный повтор'
$null=$search.Undo()
Assert-State ($search.Text -eq 'а') 'Отмена текста'
$groups.SelectedValue=$index
Sync-Window
Invoke-Editor $audit Changed @("/groups/$index/name",'Проверка КР',$true)
Sync-Window
$text=$preview.Text
$offset=$preview.VerticalOffset
Assert-State ($text.Contains('Проверка КР')) 'Предпросмотр'
Switch-Editor Free
$f=Read-Field $win freeSession
$null=$f.Execute('newFree','array')
$null=$f.Execute('patch','[{"op":"add","path":"/-","value":"001"}]')
Invoke-Editor $win ProjectDocument @(0)
Invoke-Editor $win ResetView @(0)
$win.FindName('Rows').SelectedIndex=0
Sync-Window
Invoke-Click ($win.FindName('FreeQuick').Children[0])
Invoke-Click $win.FindName('FreeUp')
Test-Key Z
Test-Key Y
Assert-State ($win.FindName('Rows').SelectedIndex -eq 0 -and $win.FindName('Rows').Items.Count -eq 2) 'Повтор свободного массива'
Test-Key Z
Test-Key Z
Assert-State ($win.FindName('Rows').SelectedIndex -eq 0 -and $win.FindName('Rows').Items.Count -eq 1) 'Отмена свободного массива'
Invoke-Editor $win ShowProfile @("$dir/Presets/InspectionPlan.json",$null,'',$false)
Sync-Window
$plan=$hostBox.Content
Assert-State ($win.Title -like '*контроля*') 'План'
Switch-Editor Audit
Assert-State ($groups.SelectedValue -eq $index -and $audit.FindName('SearchBox').Text -eq 'а') 'Поиск'

Assert-State ($preview.Text -ceq $text -and $preview.VerticalOffset -eq $offset -and ($d.Execute('modified','') -eq '1')) 'Черновик и прокрутка'
Switch-Editor Custom
Assert-State ($hostBox.Content -eq $plan) 'Внешний пресет'
Switch-Editor Free
Assert-State ($f.Execute('read','/0') -ceq '"001"' -and $win.FindName('Rows').SelectedIndex -eq 0) 'Строка'
Switch-Editor Custom
$external=Read-Field $plan session
$planFile=Join-Path $folder 'План.json'
[IO.File]::WriteAllText($planFile,'{"sections":[{"code":"1","title":"Контроль","tasks":[{"property":"Код","mode":"Заполнено"}]}]}')
$null=$external.Execute('formOpen',$planFile)
Invoke-Editor $plan RefreshForm
Invoke-Editor $plan Changed @('/sections/0/title','Изменено',$true)
Assert-State ($external.Execute('modified','') -eq '1') 'Правка плана'
Invoke-Editor $win ShowProfile @("$dir/Presets/InspectionPlan.json",$null,'',$false)
Assert-State ($hostBox.Content -eq $plan -and $external.Execute('read','/sections/0/title') -ceq '"Изменено"') 'Отмена замены'
Test-Key O
Test-Key S $false $true
Assert-State ($external.Execute('modified','') -eq '1' -and $win.FindName('Custom').Tag.StartsWith('*')) 'Отмена выбора пути'
Test-Key N
Test-Key S $false $false $true
Assert-State ($external.Execute('modified','') -eq '' -and [IO.File]::ReadAllText($planFile).Contains('Изменено')) 'Сохранение плана'
Test-Key Z
Assert-State ($external.Execute('read','/sections/0/title') -ceq '"Контроль"') 'Отмена плана'
Test-Key Y
Assert-State ($external.Execute('read','/sections/0/title') -ceq '"Изменено"') 'Повтор плана'
Test-Key Z
Switch-Editor Free
Test-Key N
Test-Key O
Test-Key S
Switch-Editor Audit
Test-Key S $false $false $true
Assert-State ($win.FindName('Custom').Tag.StartsWith('*') -and $win.FindName('Free').Tag.StartsWith('*') -and $win.FindName('Audit').Tag.StartsWith('*')) 'Скрытые изменения'
Test-Key O
Test-Key N

Assert-State (($d.Execute('tableView','')|ConvertFrom-Json).staged) 'Отказ от сброса'
Switch-Editor Free
$win.Close()
Assert-State $win.IsVisible 'Отмена закрытия'
Invoke-Editor $win ShowProfile @([string]$bad,$null,'',$false)
Switch-Editor Custom
Assert-State ($hostBox.Content -eq $plan) 'Повреждённая схема'
Switch-Editor Free
try{$null=$d.Execute('formReplace',$bad);throw 'Повреждённый файл принят'}catch [FormatException]{}
Assert-State (($d.Execute('tableView','')|ConvertFrom-Json).staged) 'Потерян черновик'
$null=$d.Execute('formReplace',$file)
Assert-State ($d.Execute('modified','') -eq '') 'Подтверждённая замена'
Switch-Editor Audit
Invoke-Editor $audit RefreshForm
Invoke-Editor $audit Changed @('/groups/0/name','Проверка',$true)
Test-Key Z
Assert-State ($d.Execute('modified','') -eq '') 'Отмена аудита'
Test-Key S $false $true
Test-Key S $false $false $true
Assert-State (!$win.FindName('Audit').Tag.StartsWith('*') -and $win.FindName('Audit').Tag.Contains('Проверка_')) 'Подпись сохранённого КР'
foreach($scale in 1.0,1.25,1.5){
    $win.Width=940*$scale
    $win.Height=665*$scale
    $win.Content.LayoutTransform=[Windows.Media.ScaleTransform]::new($scale,$scale)
    Sync-Window
    foreach($button in @($win.FindName('Custom'),$win.FindName('Free'),$win.FindName('Audit')) + @($audit.FindName('Tools').Children)){
        if($button -isnot [Windows.Controls.Button] -or !$button.IsVisible){continue}
        $pt=$button.TranslatePoint([Windows.Point]::new($button.ActualWidth,$button.ActualHeight),$win)
        Assert-State ($button.ActualWidth -gt 0 -and $pt.X -le $win.ActualWidth -and $pt.Y -lt $win.ActualHeight) "Кнопка $($button.Content) $scale"
    }
}
Switch-Editor Free
Test-Key Z
Assert-State ($f.Execute('read','').Trim() -eq '[]') 'Отмена'
$null=$f.Execute('patch','[{"op":"add","path":"/-","value":"001"}]')
$freePath=Join-Path $folder 'Массив.json'
$null=$f.Execute('save',$freePath)
Invoke-Editor $win ProjectDocument @(0)
Invoke-Editor $win ResetView @(0)
$win.FindName('Rows').SelectedIndex=0
Sync-Window
$box=$win.FindName('Inspector').Children[0].Children | Where-Object {$_ -is [Windows.Controls.TextBox]} | Select-Object -Last 1
$box.Text='002'
Test-Key S $false $false $true
Assert-State ($win.FindName('Free').Tag.StartsWith('*') -and [IO.File]::ReadAllText($freePath).Contains('001')) 'Неприменённая строка'
Assert-State ((Invoke-Editor $win get_FreeModified) -and $f.Execute('modified','') -eq '') 'Текст инспектора'
Switch-Editor Audit
$win.Close()
Assert-State ($win.IsVisible -and $box.Text -eq '002') 'Скрытый инспектор'
Switch-Editor Free
Assert-State (!$win.FindName('Rows').IsEnabled) 'Потеря ввода при навигации'
Test-Key Z
Assert-State ($win.FindName('Rows').IsEnabled -and $f.Execute('read','/0') -ceq '"001"') 'Сброс инспектора'
[IO.File]::WriteAllText($freePath,'["изменено извне"]')
Test-Key S $false $false $true
Assert-State ($win.FindName('Status').Text.Contains('изменён другой программой') -and [IO.File]::ReadAllText($freePath) -ceq '["изменено извне"]') 'Внешняя правка в WPF'
Assert-State (!(Invoke-Editor $win get_FreeModified)) 'Восстановленное значение'
# Сохраняем вид, затем создаём новое окно в изолированном профиле.
Invoke-Click $win.FindName('JsonButton')
Switch-Editor Audit
$ws=$audit.FindName('Workspace')
$ws.ColumnDefinitions[0].Width=[Windows.GridLength]::new(267,[Windows.GridUnitType]::Star)
$records.Columns[0].DisplayIndex=1
$records.Columns[0].Width=[Windows.Controls.DataGridLength]::new(170)
$audit.FindName('PreviewHeight').Height=[Windows.GridLength]::new(147)
Invoke-Click $audit.FindName('PreviewButton')
Sync-Window
$left=$ws.ColumnDefinitions[0].ActualWidth
$columnWidth=$records.Columns[0].ActualWidth
Invoke-Editor $win SaveActiveLayout
$again=[JsonConfigurator.UI.MainWindow]::new()
$again.ShowInTaskbar=$false
$again.WindowStartupLocation='Manual'
$again.Left=-5000
$again.Width=$win.Width
$again.Height=$win.Height
$again.Content.LayoutTransform=[Windows.Media.ScaleTransform]::new(1.5,1.5)
$again.Show()
$again.UpdateLayout()
$fresh=$again.FindName('FormHost').Content
Assert-State ($fresh.FindName('PreviewHeight').Height.Value -eq 0) 'Не восстановлена видимость JSON'
Assert-State ($fresh.FindName('Records').Columns[0].DisplayIndex -eq 1) 'Порядок колонок'
Assert-State ($fresh.FindName('Records').Columns[0].Width.IsAbsolute -and $fresh.FindName('Records').Columns[0].Width.Value -eq 170) 'Ручная ширина до открытия'
$second=Join-Path $folder 'Второй КР.json'
Copy-Item -LiteralPath $file -Destination $second
$null=(Read-Field $fresh session).Execute('formOpen',$second)
Invoke-Editor $fresh RefreshForm
Sync-Window
Assert-State ([Math]::Abs($fresh.FindName('Records').Columns[0].ActualWidth-$columnWidth) -lt 5) 'Ширина столбца'
Assert-State ([Math]::Abs($fresh.FindName('Workspace').ColumnDefinitions[0].ActualWidth-$left) -lt 4) 'Ширина навигации'
Invoke-Click $fresh.FindName('PreviewButton')
Assert-State ($fresh.FindName('PreviewHeight').Height.Value -eq 147) 'Высота панели'
Invoke-Click $again.FindName('ResetViewButton')
Assert-State ($fresh.FindName('Records').Columns[0].DisplayIndex -eq 0 -and $fresh.FindName('PreviewHeight').Height.Value -eq 180) 'Сброс вида'
Invoke-Click $again.FindName('Free')
Assert-State ($again.FindName('JsonPanel').Visibility -eq 'Visible') 'Раздельный вид'
$again.Close()
"OK $Configuration offset=$offset dpi=$([Windows.Media.VisualTreeHelper]::GetDpi($win).PixelsPerInchX)"
}finally{
$guard.Dispose()
if(Test-Path "$settings/JsonConfigurator/layouts-v1.json"){[IO.File]::Delete("$settings/JsonConfigurator/layouts-v1.json")}
if([IO.Directory]::Exists("$settings/JsonConfigurator")){[IO.Directory]::Delete("$settings/JsonConfigurator")}
[IO.Directory]::Delete($settings)
$win.Hide()
if($second -and (Test-Path $second)){Remove-Item -LiteralPath $second}
if($freePath -and (Test-Path $freePath)){Remove-Item -LiteralPath $freePath}
if($planFile){Remove-Item -LiteralPath $planFile}
Remove-Item -LiteralPath $file,$bad
[IO.Directory]::Delete($folder)
}