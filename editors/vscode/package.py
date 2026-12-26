"""Create a dependency-free VSIX from an explicit set of source files."""
from pathlib import Path
import json
import sys
import zipfile
import xml.etree.ElementTree as ET

base = Path(__file__).resolve().parent
version = json.loads((base / "package.json").read_text())["version"]
if version != sys.argv[2]:
    raise SystemExit("Extension version does not match release")
manifest = f'''<?xml version="1.0" encoding="utf-8"?>
<PackageManifest Version="2.0.0" xmlns="http://schemas.microsoft.com/developer/vsx-schema/2011">
  <Metadata>
    <Identity Language="en-US" Id="norf" Version="{version}" Publisher="bananchezz"/>
    <DisplayName>Norf</DisplayName>
    <Description xml:space="preserve">Norf language support and syntax checks</Description>
    <Categories>Programming Languages,Snippets</Categories>
    <Properties><Property Id="Microsoft.VisualStudio.Code.Engine" Value="^1.85.0"/></Properties>
    <License>extension/LICENSE.txt</License>
  </Metadata>
  <Installation><InstallationTarget Id="Microsoft.VisualStudio.Code"/></Installation>
  <Dependencies/>
  <Assets>
    <Asset Type="Microsoft.VisualStudio.Code.Manifest" Path="extension/package.json" Addressable="true"/>
    <Asset Type="Microsoft.VisualStudio.Services.Content.Details" Path="extension/README.md" Addressable="true"/>
    <Asset Type="Microsoft.VisualStudio.Services.Content.License" Path="extension/LICENSE.txt" Addressable="true"/>
  </Assets>
</PackageManifest>'''
types = '''<?xml version="1.0" encoding="utf-8"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
  <Default Extension="vsixmanifest" ContentType="text/xml"/>
  <Default Extension="js" ContentType="application/javascript"/>
  <Default Extension="json" ContentType="application/json"/>
  <Default Extension="md" ContentType="text/markdown"/>
  <Default Extension="txt" ContentType="text/plain"/>
</Types>'''
with zipfile.ZipFile(sys.argv[1], "w", zipfile.ZIP_DEFLATED) as z:
    z.writestr("extension.vsixmanifest", manifest)
    z.writestr("[Content_Types].xml", types)
    z.write(base.parents[1] / "LICENSE", "extension/LICENSE.txt")
    for item in ["README.md", "extension.js", "service.js", "lsp.js", "package.json",
                 "language-configuration.json", "snippets/norf.json", "syntaxes/norf.tmLanguage.json"]:
        data = (base / item).read_bytes()
        if item.endswith(".json"):
            json.loads(data)
        z.writestr("extension/" + item, data)
with zipfile.ZipFile(sys.argv[1]) as z:
    if z.testzip():
        raise SystemExit("Corrupt VSIX")
    for asset in ET.fromstring(z.read("extension.vsixmanifest")).findall(".//{*}Asset"):
        z.getinfo(asset.attrib["Path"])
