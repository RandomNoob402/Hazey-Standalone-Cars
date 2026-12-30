# Starts the app. If something goes wrong before the window is there, it shows the reason.
try {
    & (Join-Path $PSScriptRoot 'loader.ps1')
} catch {
    Add-Type -AssemblyName System.Windows.Forms
    $text = "The app could not start.`n`n$($_.Exception.Message)"
    $null = [Windows.Forms.MessageBox]::Show($text, 'Hazey Standalone Loader', 'OK', 'Error')
}
