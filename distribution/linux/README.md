# Distribution Linux x86-64 — HEXAL 3.1.0

Les paquets binaires Linux (`hexal_3.1.0_amd64.deb` et `.sha256`) sont compilés et validés sur un vrai runner Ubuntu x86-64 dans [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) et publiés automatiquement sur GitHub Releases via [`.github/workflows/release.yml`](../../.github/workflows/release.yml).

## Construction locale sur Linux

```bash
./construire-linux.sh
./packaging/linux/construire-deb.sh
sudo dpkg -i dist/hexal_3.1.0_amd64.deb
```
