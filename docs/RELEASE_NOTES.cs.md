# RepoGuard 1.0.7

Aktualizace pro Windows x64 pod licencí MIT. [Přehled změn](../CHANGELOG.md)

- Čtení podporovaných deklarovaných kódování Pythonu včetně Big5/CP950. Otisky a velikosti nadále odpovídají původním bajtům souboru.
- Evidence místních odkazů na sousední složky, například pytest current, bez jejich následování. Skutečné cíle musí být samostatně zkontrolované běžnou ověřenou cestou.
- Nebezpečné odkazy a nepodporovaná kódování nadále znamenají neúplnou kontrolu a mají vysvětlení v češtině i angličtině.
- Zachovány vyšší kapacity verze 1.0.6 a oprava překreslování tlačítek z verze 1.0.5.

Kontrola obou nahlášených repozitářů proběhla úplně. Jejich soubory ani výchozí stavy nebyly změněny nebo schváleny. Prošlo všech šest scénářů CTest a izolovaný test hromadného schválení v nativním GUI. Testy zahrnují změnu cíle odkazu, zneplatnění chráněného spuštění, odmítnutí externích a cyklických odkazů, kontrolu kódování a zachování původních otisků. [Testy](TESTING.md) · [Hranice podpory](COMPATIBILITY.md)

Po aktualizaci spusťte u problémových repozitářů **Zkontrolovat**, přezkoumejte úplné výsledky a výchozí stavy schvalte výslovně. RepoGuard nepřepisuje kódování souborů ani odkazy. Jiné nepodporované typy odkazů nebo kódování zůstávají neověřené.

Instalátor a přenosný ZIP nejsou digitálně podepsané. Doprovází je kontrolní součty SHA-256. Zachovávají existující nastavení a výchozí stavy a neobsahují testovací programy ani data. [Stáhnout RepoGuard 1.0.7](https://github.com/barraka007-coder/RepoGuard/releases/tag/v1.0.7).
