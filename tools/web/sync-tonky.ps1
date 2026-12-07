# Rebuild and publish OpenClonk Web with a private Windows OpenSSH key copy.
[CmdletBinding()]
param(
  [string]$Identity = $env:SYNC_PEM,
  [string]$BuildDir,
  [switch]$SkipBuild
)

$ErrorActionPreference = 'Stop'
$python = (Get-Command python -ErrorAction Stop).Source
$deploy = Join-Path $PSScriptRoot 'deploy_tonky.py'
$arguments = @('-B', $deploy)
if ($BuildDir) { $arguments += @('--build-dir', $BuildDir) }
if ($SkipBuild) { $arguments += '--skip-build' }

if (!$Identity) {
  $sharedKey = Join-Path $PSScriptRoot '../../../awsIrcBouncer.pem'
  if (Test-Path -LiteralPath $sharedKey -PathType Leaf) { $Identity = $sharedKey }
}
if (!$Identity) {
  # Let OpenSSH use its existing configuration, agent, or default identities.
  & $python @arguments
  exit $LASTEXITCODE
}

$source = (Resolve-Path -LiteralPath $Identity).ProviderPath
$tempRoot = [System.IO.Path]::GetTempPath()
$folder = Join-Path $tempRoot ('openclonk-ssh-' + [guid]::NewGuid().ToString('N'))
$key = Join-Path $folder 'identity.pem'
$sid = [System.Security.Principal.WindowsIdentity]::GetCurrent().User
New-Item -ItemType Directory -Path $folder | Out-Null
try {
  $acl = [System.Security.AccessControl.DirectorySecurity]::new()
  $acl.SetOwner($sid)
  $acl.SetAccessRuleProtection($true, $false)
  $grant = [System.Security.AccessControl.FileSystemAccessRule]::new(
    $sid, 'FullControl', 'ContainerInherit,ObjectInherit', 'None', 'Allow'
  )
  $acl.AddAccessRule($grant)
  Set-Acl -LiteralPath $folder -AclObject $acl
  Copy-Item -LiteralPath $source -Destination $key
  $keyAcl = Get-Acl -LiteralPath $key
  $users = $keyAcl.GetAccessRules($true, $true, [System.Security.Principal.SecurityIdentifier])
  if ($users.Count -ne 1 -or $users[0].IdentityReference -ne $sid) {
    throw 'The temporary SSH key is not private to this Windows account.'
  }
  & $python @arguments --identity $key
  $status = $LASTEXITCODE
} finally {
  if (Test-Path -LiteralPath $key) { Remove-Item -LiteralPath $key -Force }
  Remove-Item -LiteralPath $folder
}
exit $status
