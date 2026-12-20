# RepoGuard 1.0.4

RepoGuard 1.0.4 je aktualizace pro Windows 11 x64 s licencí MIT. Zahrnuje změny správy repozitářů z verzí 1.0.1 až 1.0.3. [Úplný přehled změn](../CHANGELOG.md)

- **Sledovat složku** najde repozitáře v nadřazené složce a zapne jejich sledování. Až do složky přidáte další repozitáře, akci zopakujte. Původní limit osmi sledovaných repozitářů byl odstraněn.
- Repozitáře mají oddělené seznamy **Nalezené repozitáře** a **Sledované repozitáře**. Pomocí Ctrl nebo Shift lze pracovat s více položkami. **Odebrat** vyřadí vybrané položky z evidence a zachová jejich složky Gitu i výchozí stavy.
- Ve sledovaném seznamu vyberte více repozitářů nebo stiskněte Ctrl+A. **Schválit výchozí stavy** připraví přehled po repozitářích. Podrobnosti otevřete dvojklikem nebo klávesou Enter. Celou skupinu uložíte volbou **Potvrdit výchozí stavy**. Velké přehledy se ukládají do dočasného místního souboru a podrobnosti se načítají po jednom repozitáři.
- Fajfka u repozitáře označuje uložený výchozí stav. Číslo verze se zobrazuje vedle nadpisu RepoGuard.

Aktualizace zachovává evidované repozitáře, sledování a výchozí stavy. Instalátor a přenosná aplikace jsou nepodepsané. Vydání na GitHubu obsahuje kontrolní součty SHA-256 pro oba balíčky. [Návod k instalaci](../README.cs.md) · [Model hrozeb](THREAT_MODEL.md)

Hromadné schválení bylo ověřeno se skupinou s 10 803 nálezy včetně zobrazení fajfek po restartu. Všechny čtyři regresní scénáře prošly s testovacími daty v systémové dočasné složce. [Výsledky testů](TESTING.md) · [Měření výkonu](BENCHMARKS.md)
