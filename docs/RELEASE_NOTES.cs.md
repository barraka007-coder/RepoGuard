# RepoGuard 1.0.0

RepoGuard hledá změny integrity a bezpečnostní indikátory ve vývojovém prostředí a repozitářích Gitu. Má nativní české a anglické rozhraní pro Windows 11 x64 a licenci MIT. [Přehled a instalace](../README.cs.md)

**GitHub Inspector** kontroluje vybraný repozitář a větev na vyžádání. Výsledky uvádějí datum a přesný commit a lze je srovnat se samostatně schváleným vzdáleným výchozím stavem. Veřejné repozitáře lze kontrolovat anonymně. Pro soukromé repozitáře použijte krátkodobý token omezený na čtení vybraných projektů.

**Místní funkce** pracují offline. RepoGuard může sledovat repozitáře po minimalizaci do oznamovací oblasti a volitelně se spustit po přihlášení aktuálního uživatele. Chráněné spuštění podporuje ověřené samostatné CLI Codexu pro Windows.

Instalátor x64 běží s právy běžného uživatele, nabízí češtinu i angličtinu a při aktualizaci zachovává uživatelská data. Pro chod bez instalace rozbalte přenosný ZIP včetně souboru pravidel. Ověřte součty SHA-256. Instalátor a aplikace jsou nepodepsané a Windows u nich nemůže ověřit identitu vydavatele. [Model hrozeb a omezení](THREAT_MODEL.md)

Před zveřejněním viz [pokrytí testů](TESTING.md), [měření](BENCHMARKS.md) a [bezpečnostní audit](RELEASE_SECURITY.md).
