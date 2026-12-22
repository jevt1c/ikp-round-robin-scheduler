# Distributed Task Scheduler – Round Robin (tema 3b)

## Tekst zadatka

Implementirati sistem za raspodelu posla čvorovima. Klijent predaje zadatak Scheduler-u, koji ga prosleđuje Worker-u. Worker izvršava zadatak i odgovor vraća Scheduler-u, koji ga zatim prosleđuje Client-u. Klijentu treba onemogućiti da pošalje više zahteva dok ne dobije odgovor. Zadatak ima jednostavnu strukturu: oznaku operacije i vrednosti koje u njoj učestvuju (npr. `task=SUM, start=1, end=1000` znači sabrati sve brojeve od 1 do 1000).

Za razliku od 3a, ispravnost poruke se ne proverava, već primalac po preuzimanju samo pošalje signal da je poruka primljena (ACK). Raspodela zadataka se radi Round Robin mehanizmom: proverava se koliko koji Worker trenutno obavlja zadataka, pronalazi se najmanje zauzet i njemu se dodeljuje zadatak. Worker ima thread pool i izvršava više zadataka istovremeno, pa se broji **broj aktivnih zadataka** (varijanta za dodatne poene).

U nastavku je opisan tok izrade dizajna.

---

## 1. Prikupljanje informacija potrebnih za dizajn

1. **Celine i broj komponenti (konzolnih aplikacija)** → Scheduler, Worker, Client.
   Pokreće se jedan Scheduler, proizvoljan broj Worker-a i proizvoljan broj Client-a.

2. **Prijavljivanje Worker-a**
   1. Koliko proces Worker živi → dok ga korisnik ne ugasi ili dok Scheduler ne javi da se gasi.
   2. Koji podaci se šalju pri prijavi → samo poruka `REGISTER`; Scheduler mu sam dodeljuje id.
   3. Kako se Worker povezuje → Worker se poveže na port za Worker-e i pošalje `REGISTER`. Scheduler u niz Worker-a upiše strukturu u kojoj su accepted soket, id i brojač aktivnih zadataka (na početku 0), pa Worker-u vrati `ACK`.

3. **Slanje zadatka od Client-a**
   1. Koliko proces Client živi → dok korisnik ne izađe. Može da pošalje više zadataka, ali uvek jedan po jedan: sledeći tek kad stigne rezultat prethodnog.
   2. Koji podaci se šalju Scheduler-u → oznaka operacije, `start`, `end`.
   3. Šta Client dobija → `ACK` da je zadatak primljen, a kasnije `RESULT` (id zadatka i rezultat), na koji vraća `ACK`.
   4. Kako se zabranjuje drugi zahtev → Client je jednonitni i blokirajući: posle slanja čeka `ACK`, pa `RESULT`, i tek tada korisnik može da unese novi zadatak.

4. **Obrada zadatka na Scheduler-u**
   1. Scheduler primi `TASK`, vrati `ACK`, dodeli zadatku jedinstven id i zapamti koji klijent ga je poslao.
   2. Izabere Worker-a Round Robin mehanizmom (poglavlje 2) i poveća mu brojač aktivnih zadataka.
   3. Pošalje `TASK` Worker-u, a Worker vrati `ACK`.
   4. Worker izračuna rezultat i pošalje `RESULT`. Scheduler vrati `ACK` i smanji Worker-u brojač aktivnih zadataka.
   5. Scheduler po id-u zadatka nađe klijenta i prosledi mu `RESULT`; klijent vrati `ACK`.

5. **Operacija** → `SUM`: zbir svih celih brojeva od `start` do `end`. Računa se petljom (ne formulom), da bi zadatak zaista trošio procesorsko vreme i da bi se raspodela opterećenja mogla izmeriti. Rezultat je 64-bitni ceo broj.

---

## 2. Round Robin izbor Worker-a

Scheduler pamti indeks poslednjeg izabranog Worker-a (`poslednji`). Za svaki novi zadatak:

1. Prolazi kroz niz Worker-a počevši od `poslednji + 1`, ukrug (`(i + 1) % N`), tačno jednom.
2. Bira Worker-a sa **najmanjim brojem aktivnih zadataka**. Kod jednakih vrednosti pobeđuje prvi na koga naiđe, tj. onaj koji je sledeći po redu.
3. Postavlja `poslednji` na izabranog i povećava mu brojač aktivnih zadataka.

Kada su svi jednako zauzeti, zadaci idu redom W1, W2, W3, W1… (čist Round Robin). Kada neko ima manje posla, dobija ga on.

**Primer** (3 Worker-a, `poslednji = W1`):

| Aktivni zadaci W1, W2, W3 | Prolaz | Izabran |
|---|---|---|
| 0, 0, 0 | W2, W3, W1 | W2 |
| 0, 1, 0 | W3, W1, W2 | W3 |
| 0, 1, 1 | W1, W2, W3 | W1 |
| 1, 0, 1 (W2 završio) | W2, W3, W1 | W2 |

Brojač se povećava kada Scheduler pošalje zadatak, a smanjuje kada stigne `RESULT`. On zato tačno pokazuje koliko zadataka Worker trenutno ima (u radu ili u svom redu).

---

## 3. Prva verzija dizajna (za ocenu 8)

Slika: `dizajn_v1.svg`

**Kratak opis.** Scheduler ima jednu nit **TS** koja preko `select` prati sve sokete: dva soketa za osluškivanje (port 5000 za klijente, port 5001 za Worker-e) i sve accepted sokete. U istoj niti se prihvataju nove veze, primaju zadaci od klijenata, bira Worker, šalje mu zadatak, primaju rezultati i prosleđuju klijentima. Worker-i su u **listi** (soket, id, brojač zadataka), kao i zadaci koji su u toku (id zadatka, soket klijenta). Worker je jednonitan: primi zadatak, izračuna ga, pošalje rezultat. Pošto radi jedan po jedan zadatak, brojač meri koliko je zadataka do sada uradio (osnovna varijanta iz specifikacije).

---

## 4. Uska grla

Client i Worker su jednostavni. Uska grla su u Scheduler-u, uz jedno u Worker-u.

- **Sve se radi u jednoj niti TS.** Dok obrađuje poruke Worker-a, ne prima zadatke klijenata, i obrnuto. Kada zadatak stigne, a nijedan Worker nije prijavljen, nema gde da ga stavi.
  - Razdvojiti na dve niti: **TK** prima samo klijente, **TW** samo Worker-e.
  - Zadatke klijenata upisivati u **proširivi kružni bafer** (šablon proizvođač–potrošač). TK samo upisuje, a posebna nit **TD** (dispečer) skida zadatke, bira Worker-a i šalje ga. Proširivi je zato da TK nikad ne čeka na slobodno mesto. Ako nema nijednog Worker-a, zadatak čeka u redu.
- **`send` može da potraje.** Slanje rezultata klijentu ne treba da zadržava prijem rezultata od Worker-a.
  - TW samo upisuje rezultat u drugi kružni bafer, a nit **TR** ga skida i šalje klijentu.
  - Na isti soket sada šalju dve niti (klijentu: TK šalje `ACK`, TR šalje `RESULT`; Worker-u: TD šalje `TASK`, TW šalje `ACK`). Zato svaki soket dobija svoju **kritičnu sekciju**.
- **Lista nije dobra za traženje po id-u.** Za svaki rezultat traži se zadatak po id-u, a zatim klijent po id-u: u listi je to O(n).
  - Zadatke i klijente čuvati u **HashMap-ama** (prosečno O(1)).
  - Worker-a ima malo i stalno se svi prolaze (izbor najmanje zauzetog), pa za njih ostaje **niz**.
- **Worker radi jedan zadatak u isto vreme.** Dugačak zadatak zadržava sve iza sebe, a procesor ima više jezgara.
  - Worker dobija **thread pool**: nit za prijem samo upisuje zadatak u lokalni red, a niti iz pool-a ga izvršavaju. Brojač u Scheduler-u tada meri broj **aktivnih** zadataka, kako specifikacija traži za dodatne poene.

---

## 5. Druga verzija dizajna (za ocenu 10)

Slika: `dizajn_v2.svg`

**Kratak opis.** Scheduler ima četiri glavne niti. **TK** preko `select` prihvata klijente (port 5000) i prima njihove zadatke: za svaki vrati `ACK`, upiše ga u HashMap zadataka i stavi u proširivi kružni bafer zadataka. **TD** skida zadatke iz tog bafera, Round Robin mehanizmom bira najmanje zauzetog Worker-a i šalje mu zadatak. **TW** preko `select` prihvata Worker-e (port 5001) i prima od njih `ACK` i `RESULT`: za rezultat vrati `ACK`, smanji brojač Worker-a i upiše rezultat u proširivi kružni bafer rezultata. **TR** skida rezultate i prosleđuje ih klijentima. Svaki accepted soket ima svoju kritičnu sekciju. Worker ima nit za prijem, koja zadatke stavlja u svoj kružni bafer, i thread pool čije niti zadatke izvršavaju i šalju rezultate.

### 5.1 Niti

| Proces | Nit | Posao |
|---|---|---|
| Scheduler | main | inicijalizacija, pokretanje niti, čeka komandu za gašenje |
| Scheduler | TK | `select` nad soketom za klijente i svim soketima klijenata; prihvata veze, prima `TASK` i `ACK` |
| Scheduler | TD | potrošač reda zadataka; Round Robin izbor; šalje `TASK` Worker-u |
| Scheduler | TW | `select` nad soketom za Worker-e i svim soketima Worker-a; prima `REGISTER`, `ACK`, `RESULT` |
| Scheduler | TR | potrošač reda rezultata; šalje `RESULT` klijentu |
| Worker | main | povezivanje, `REGISTER`, pokretanje niti, gašenje |
| Worker | TRecv | prima `TASK`, vraća `ACK`, stavlja zadatak u lokalni red |
| Worker | T1…Tn (pool) | uzimaju zadatke iz reda, računaju, šalju `RESULT` |
| Client | main | unos zadatka, slanje, čekanje `ACK` i `RESULT`, slanje `ACK` |

### 5.2 Strukture podataka

| Struktura | Gde | Sadrži | Zašto baš ona |
|---|---|---|---|
| Proširivi kružni bafer zadataka | Scheduler | zadaci koji čekaju dodelu | FIFO red između TK i TD; proširiv da TK nikad ne čeka |
| Proširivi kružni bafer rezultata | Scheduler | rezultati koji čekaju slanje klijentu | FIFO red između TW i TR |
| HashMap zadataka (id → zadatak) | Scheduler | id, id klijenta, id Worker-a, operacija, start, end | za svaki `RESULT` traži se zadatak po id-u |
| HashMap klijenata (id → klijent) | Scheduler | id, soket, kritična sekcija soketa | TR traži klijenta po id-u |
| Niz Worker-a | Scheduler | id, soket, kritična sekcija soketa, broj aktivnih zadataka, broj urađenih, da li je aktivan | malo elemenata, uvek se prolazi ceo (Round Robin), pristup po indeksu O(1) |
| Kružni bafer zadataka | Worker | primljeni zadaci | red između TRecv i thread pool-a |
| Thread pool | Worker | n unapred napravljenih niti (podrazumevano 4) | nit se pravi jednom, a ne za svaki zadatak |

Sve strukture su samostalno implementirane, bez STL-a, i nalaze se u zajedničkoj biblioteci koju koriste sva tri projekta.

### 5.3 Sinhronizacija

| Deljeni resurs | Ko pristupa | Zaštita |
|---|---|---|
| Kružni bafer zadataka | TK upisuje (i TW kad vraća zadatke), TD čita | kritična sekcija + semafor „ima zadataka“ |
| Kružni bafer rezultata | TW upisuje, TR čita | kritična sekcija + semafor „ima rezultata“ |
| HashMap zadataka | TK dodaje, TD upisuje kom Worker-u je dodeljen, TW uklanja | kritična sekcija |
| HashMap klijenata | TK menja, TR čita | SRW lock (više čitalaca, jedan pisac) |
| Niz Worker-a | TW menja (prijava, odjava), TD čita | SRW lock |
| Brojač aktivnih zadataka Worker-a | TD povećava, TW smanjuje | `InterlockedIncrement` / `InterlockedDecrement` |
| Soket klijenta | TK (`ACK`), TR (`RESULT`) | kritična sekcija po soketu |
| Soket Worker-a (u Scheduler-u) | TD (`TASK`), TW (`ACK`) | kritična sekcija po soketu |
| Soket u Worker-u | TRecv (`ACK`), niti pool-a (`RESULT`) | kritična sekcija |
| Kružni bafer u Worker-u | TRecv upisuje, niti pool-a čitaju | kritična sekcija + semafor |

Pravilo za izbegavanje dead-lock-a: brave se uvek zaključavaju istim redosledom (niz Worker-a ili mapa klijenata, pa mapa zadataka ili soket) i nijedna nit ne čeka semafor dok drži kritičnu sekciju.

---

## 6. Protokol

Sva komunikacija je preko TCP-a. Pošto je TCP tok bajtova, svaka poruka počinje zaglavljem sa tipom i dužinom, a primalac čita tačno toliko bajtova (`recvAll`). Svi brojevi idu u mrežnom redosledu bajtova (`htonl`, `htonll`). Strukture se šalju sa `#pragma pack(1)`.

```
[tip 1 B][dužina sadržaja 4 B][sadržaj]
```

| Tip | Smer | Sadržaj |
|---|---|---|
| `REGISTER` | Worker → Scheduler | – |
| `TASK` | Client → Scheduler | id zadatka (4 B, Client šalje 0), operacija (1 B), start (8 B), end (8 B) |
| `TASK` | Scheduler → Worker | isto, sa id-em koji je dodelio Scheduler |
| `RESULT` | Worker → Scheduler, Scheduler → Client | id zadatka (4 B), rezultat (8 B) |
| `ACK` | svi smerovi | tip potvrđene poruke (1 B), id zadatka (4 B) |
| `SHUTDOWN` | Scheduler → Worker, Client | – |

### Tok jednog zadatka

1. Client → Scheduler: `TASK(SUM, 1, 1000)`
2. Scheduler → Client: `ACK(TASK)`
3. Scheduler → Worker: `TASK(id=7, SUM, 1, 1000)`
4. Worker → Scheduler: `ACK(TASK, 7)`
5. Worker → Scheduler: `RESULT(7, 500500)`
6. Scheduler → Worker: `ACK(RESULT, 7)`
7. Scheduler → Client: `RESULT(7, 500500)`
8. Client → Scheduler: `ACK(RESULT, 7)`; tek sada Client može da pošalje novi zadatak.

---

## 7. Posebni slučajevi

| Slučaj | Ponašanje |
|---|---|
| Nema nijednog prijavljenog Worker-a | zadatak ostaje u redu; TD čeka dok se neki Worker ne prijavi |
| Worker prekine vezu dok ima zadatke | Worker se uklanja iz niza, a njegovi nezavršeni zadaci se vraćaju u red zadataka, da klijent ne bi zauvek čekao |
| Client prekine vezu pre rezultata | rezultat se odbacuje, a zadatak briše iz mape |

---

## 8. Uredno gašenje

**Scheduler** (na komandu korisnika):
1. postavi zastavicu za kraj;
2. probudi TD i TR (event za kraj u redovima); TK i TW to primete jer `select` ima kratak timeout;
3. sačeka sve niti (`WaitForMultipleObjects`);
4. pošalje `SHUTDOWN` svim Worker-ima i klijentima (tek sada, da se zadaci Worker-a koji odlaze ne bi vraćali u red tokom gašenja);
5. zatvori sve sokete, oslobodi sve strukture, `DeleteCriticalSection`, `CloseHandle`, `WSACleanup`.

**Worker** (na `SHUTDOWN` ili komandu korisnika): isto, uz gašenje niti thread pool-a.

**Client**: na `SHUTDOWN` ili kada korisnik izađe zatvara soket i završava.

Posle gašenja ne sme ostati nijedna nit, handle, soket ni zauzeta memorija, što se dokazuje UMDH izveštajem i Performance Monitor-om.

---

## 9. Šta se namerno ne radi (van specifikacije 3b)

- Provera ispravnosti poruka (kontrolne sume): to je 3a; u 3b se samo šalje `ACK`.
- Prioriteti zadataka i administratorski proces: to je 3c.
