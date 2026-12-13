# Tema: Podul cu greutate limitată

## Parametrii variantei
* **W = 4** tone (greutatea maximă admisă simultan pe pod)
* **K = 3** mașini (numărul maxim de mașini din sens opus care pot intra înaintea unei mașini aflate în așteptare)
* **P = 1** mașină (numărul maxim de mașini din același sens, sosite ulterior, care pot depăși o mașină aflată în așteptare)
* **Mecanisme de sincronizare:** exclusiv semafoare POSIX (`sem_t`) pe Linux și semafoare Win32 (`CreateSemaphore`) pe Windows.

## Arhitectura sincronizării
Starea comună a podului (sensul activ, numărul de mașini de pe pod, greutatea curentă și cele două cozi FIFO de așteptare `wait_q[N]`, `wait_q[S]`) este protejată printr-un semafor binar `mtx` inițializat cu `1`. Fiecare mașină care nu poate intra imediat este adăugată la finalul cozii sensului său, eliberează `mtx` și așteaptă fără *busy-waiting* pe un semafor individual `sem` inițializat cu `0`. La intrarea sau ieșirea de pe pod, firul curent caută următoarea mașină eligibilă și îi transferă direct controlul exclusiv (*pass-the-baton*) prin incrementarea semaforului acesteia.

## Respectarea regulilor f) și g)
* **Regula f) ($K = 3$):** Fiecare mașină aflată în coada de așteptare are un contor `opp_entered` (inițializat cu `0`), incrementat ori de câte ori intră pe pod o mașină din sensul opus. Înainte de a permite intrarea unei mașini din sensul `dir`, funcția `can_enter` verifică prima (cea mai veche) mașină din coada opusă `wait_q[1 - dir]`. Dacă `opp_entered >= 3`, accesul mașinilor noi din sensul `dir` este oprit, podul se golește pe măsură ce mașinile active ies, iar trecerea este cedată sensului opus. În cazul în care ambele cozi ating simultan limita $K$ când podul este gol, departajarea se face alternând față de ultimul sens activ (`1 - last_dir`), prevenind blocajul reciproc (*deadlock*).
* **Regula g) ($P = 1$):** Fiecare mașină din coadă are un contor `same_entered_after` (inițializat cu `0`), incrementat pentru toate mașinile aflate înaintea ei în aceeași coadă atunci când o mașină sosită mai târziu intră înaintea lor. O mașină de pe poziția `idx` poate depăși mașinile din fața ei (`0 .. idx - 1`) doar dacă fiecare dintre acestea are `same_entered_after < 1`. Astfel, o mașină grea (ex. 3 tone) care așteaptă eliberarea greutății pe pod poate fi depășită de cel mult o mașină mai ușoară venită după ea.

## Compatibilitatea cu regula e)
Regula **e)** interzice reținerea unei mașini **fără motiv** și cere intrarea imediată atunci când pe pod nu circulă mașini din sens opus, greutatea încape în limita $W = 4$ și nu așteaptă nicio mașină din sens opus:
* **Față de regula f):** dacă nu există mașini în așteptare pe sensul opus (`wait_q[1 - dir]` este goală), condiția `opp_entered >= K` nu se activează niciodată, deci regula **f)** nu blochează nicio intrare.
* **Față de regula g):** o mașină din același sens care încape ca greutate este reținută doar dacă înaintea ei așteaptă o mașină mai grea care a atins deja limita de $P = 1$ depășiri. Aceasta este o restricție impusă explicit de regula **g)** pentru a preveni înfometarea mașinilor grele, nu o reținere fără motiv; în lipsa unei astfel de mașini în față, intrarea are loc imediat.
