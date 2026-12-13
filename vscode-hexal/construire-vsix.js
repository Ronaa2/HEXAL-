// Packages vscode-hexal into a standard .vsix archive (ZIP with VSIX manifest)
// Uses zero external npm dependencies (uses PowerShell Compress-Archive on Windows or zip on POSIX).
const fs = require('fs');
const path = require('path');
const cp = require('child_process');

const extDir = __dirname;
const pkg = JSON.parse(fs.readFileSync(path.join(extDir, 'package.json'), 'utf8'));
const vsixName = `${pkg.name}-${pkg.version}.vsix`;
const vsixPath = path.join(extDir, vsixName);
const stage = path.join(extDir, '.vsix-stage');

fs.rmSync(stage, { recursive: true, force: true });
fs.mkdirSync(path.join(stage, 'extension'), { recursive: true });

const contentTypes = `<?xml version="1.0" encoding="utf-8"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
  <Default Extension=".json" ContentType="application/json"/>
  <Default Extension=".js" ContentType="application/javascript"/>
  <Default Extension=".md" ContentType="text/markdown"/>
  <Default Extension=".vsixmanifest" ContentType="text/xml"/>
</Types>`;

const manifest = `<?xml version="1.0" encoding="utf-8"?>
<PackageManifest Version="2.0.0" xmlns="http://schemas.microsoft.com/developer/vsx-schema/2011" xmlns:d="http://schemas.microsoft.com/developer/vsx-schema-design/2011">
  <Metadata>
    <Identity Language="en-US" Id="${pkg.name}" Version="${pkg.version}" Publisher="${pkg.publisher}"/>
    <DisplayName>${pkg.displayName}</DisplayName>
    <Description xml:space="preserve">${pkg.description}</Description>
    <Tags>hexal,french,compiler,lsp</Tags>
    <Categories>Programming Languages,Linters,Formatters,Snippets</Categories>
    <GalleryFlags>Public</GalleryFlags>
  </Metadata>
  <Installation>
    <InstallationTarget Id="Microsoft.VisualStudio.Code"/>
  </Installation>
  <Dependencies/>
  <Assets>
    <Asset Type="Microsoft.VisualStudio.Code.Manifest" Path="extension/package.json" Addressable="true"/>
    <Asset Type="Microsoft.VisualStudio.Services.Content.Details" Path="extension/README.md" Addressable="true"/>
  </Assets>
</PackageManifest>`;

fs.writeFileSync(path.join(stage, '[Content_Types].xml'), contentTypes, 'utf8');
fs.writeFileSync(path.join(stage, 'extension.vsixmanifest'), manifest, 'utf8');

const filesToCopy = [
  'package.json', 'extension.js', 'language-configuration.json', 'README.md',
  'INSTALLATION.md', 'syntaxes/hexal.tmLanguage.json', 'snippets/hexal.json'
];
for (const rel of filesToCopy) {
  const src = path.join(extDir, rel);
  const dst = path.join(stage, 'extension', rel);
  fs.mkdirSync(path.dirname(dst), { recursive: true });
  fs.copyFileSync(src, dst);
}

if (fs.existsSync(vsixPath)) fs.unlinkSync(vsixPath);

if (process.platform === 'win32') {
  const tmpZip = vsixPath + '.zip';
  if (fs.existsSync(tmpZip)) fs.unlinkSync(tmpZip);
  const ps = `Add-Type -AssemblyName System.IO.Compression.FileSystem; [System.IO.Compression.ZipFile]::CreateFromDirectory('${stage.replace(/'/g, "''")}', '${tmpZip.replace(/'/g, "''")}')`;
  cp.execFileSync('powershell', ['-NoProfile', '-Command', ps], { stdio: 'inherit' });
  fs.renameSync(tmpZip, vsixPath);
} else {
  cp.execFileSync('zip', ['-r', vsixPath, '.'], { cwd: stage, stdio: 'inherit' });
}

fs.rmSync(stage, { recursive: true, force: true });
console.log(`VSIX généré : ${vsixPath}`);
