# TabExtend Virtual Display Driver Installation & Rollback (Windows 10 Build 19045 / IddCx 1.5)

> **Safety Notice:** Never install an unsigned driver automatically. Test-signing mode should be used in a VM or test environment first, and requires explicit administrator confirmation.

## 1. Build the Driver
Open **x64 Native Tools Command Prompt for VS 2022** (with WDK 10.0.19041.0+ installed):
```cmd
msbuild TabExtend\windows\driver\TabExtendIdd.vcxproj /p:Configuration=Release /p:Platform=x64
```

## 2. Create & Trust a Test Certificate (Administrator)
```powershell
$cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject "CN=TabExtendTest" -CertStoreLocation "Cert:\LocalMachine\My"
Export-Certificate -Cert $cert -FilePath "$env:TEMP\TabExtendTest.cer"
Import-Certificate -FilePath "$env:TEMP\TabExtendTest.cer" -CertStoreLocation "Cert:\LocalMachine\Root"
Import-Certificate -FilePath "$env:TEMP\TabExtendTest.cer" -CertStoreLocation "Cert:\LocalMachine\TrustedPublisher"
```
Sign the driver package using `signtool.exe` from the Windows SDK, then enable test-signing (requires reboot):
```cmd
bcdedit /set testsigning on
```

## 3. Install the Virtual Display Adapter (Administrator)
Using `devcon.exe` from the WDK:
```cmd
devcon install TabExtend\windows\driver\x64\Release\TabExtendIdd\TabExtendIdd.inf Root\TabExtendIdd
```
Verify in **Device Manager -> Display adapters** that **TabExtend Virtual Display Adapter** appears.

## 4. Rollback & Uninstall
1. Remove the virtual monitor in TabExtend (`Remove Virtual`) or disable the adapter in Device Manager.
2. Uninstall the device and driver store package:
   ```cmd
   devcon remove Root\TabExtendIdd
   pnputil /enum-drivers
   pnputil /delete-driver oem<XX>.inf /uninstall /force
   ```
3. Disable test-signing and reboot:
   ```cmd
   bcdedit /set testsigning off
   ```
