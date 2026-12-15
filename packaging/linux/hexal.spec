Name:           hexal
Version:        3.0.3
Release:        1%{?dist}
Summary:        HEXAL 3.0.3 — Écosystème de programmation natif français
License:        MIT
URL:            https://github.com/Ronaa2/HEXAL-
Requires:       qt6-qtbase, qt6-qtbase-gui, qt6-qtdeclarative, qt6-qtmultimedia, qt6-qtsvg, mesa-libGL

%description
Langage de programmation généraliste en français doté d'un compilateur natif x86-64
indépendant, de 31 modules standard certifiés, d'un moteur graphique Qt 6, d'un moteur
3D OpenGL modulaire, d'un serveur LSP, d'un débogueur DAP et d'un serveur MCP officiel.

%install
mkdir -p %{buildroot}/usr/local/bin %{buildroot}/usr/local/lib/hexal %{buildroot}/usr/local/share/hexal
cp -f %{_sourcedir}/hexal %{buildroot}/usr/local/bin/hexal
if [ -f %{_sourcedir}/libhexal_qt6.so ]; then cp -f %{_sourcedir}/libhexal_qt6.so %{buildroot}/usr/local/lib/hexal/; fi
if [ -f %{_sourcedir}/libhexal_3d.so ]; then cp -f %{_sourcedir}/libhexal_3d.so %{buildroot}/usr/local/lib/hexal/; fi
if [ -f %{_sourcedir}/LICENSE ]; then cp -f %{_sourcedir}/LICENSE %{buildroot}/usr/local/share/hexal/; fi
if [ -f %{_sourcedir}/VERSION ]; then cp -f %{_sourcedir}/VERSION %{buildroot}/usr/local/share/hexal/; fi

%files
/usr/local/bin/hexal
/usr/local/lib/hexal
/usr/local/share/hexal
