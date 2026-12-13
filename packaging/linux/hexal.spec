Name:           hexal
Version:        3.0.0
Release:        1%{?dist}
Summary:        HEXAL 3.0.0 — The Intelligent Native Development Ecosystem
License:        MIT
URL:            https://hexal.dev

%description
Langage de programmation généraliste en français doté d'un compilateur natif x86-64
indépendant, d'un moteur graphique Qt 6, d'un moteur 3D OpenGL modulaire,
d'un serveur LSP, d'un débogueur DAP et d'un serveur MCP officiel.

%install
mkdir -p %{buildroot}/usr/local/bin %{buildroot}/usr/local/lib/hexal %{buildroot}/usr/local/share/hexal
cp -f %{_sourcedir}/hexal %{buildroot}/usr/local/bin/hexal
if [ -f %{_sourcedir}/libhexal_qt6.so ]; then cp -f %{_sourcedir}/libhexal_qt6.so %{buildroot}/usr/local/lib/hexal/; fi
if [ -f %{_sourcedir}/libhexal_3d.so ]; then cp -f %{_sourcedir}/libhexal_3d.so %{buildroot}/usr/local/lib/hexal/; fi

%files
/usr/local/bin/hexal
/usr/local/lib/hexal
/usr/local/share/hexal
