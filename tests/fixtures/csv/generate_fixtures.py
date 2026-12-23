#!/usr/bin/env python3
"""Regenerates the CSV fixtures in this directory. All data is made up.

The account IBAN DE89370400440532013000 is the standard documentation example IBAN (it has a
valid checksum, so the program accepts it for an account). Counterparty IBANs are placeholders.

Run from anywhere:  python tests/fixtures/csv/generate_fixtures.py
"""

from pathlib import Path

HERE = Path(__file__).resolve().parent
OWN = "DE89370400440532013000"

SPARKASSE_HEADER = (
    "Auftragskonto;Buchungstag;Valutadatum;Buchungstext;Verwendungszweck;Glaeubiger ID;"
    "Mandatsreferenz;Kundenreferenz (End-to-End);Sammlerreferenz;Lastschrift Ursprungsbetrag;"
    "Auslagenersatz Ruecklastschrift;Beguenstigter/Zahlungspflichtiger;Kontonummer/IBAN;"
    "BIC (SWIFT-Code);Betrag;Waehrung;Info;Kategorie"
)


def sparkasse_row(day, value_day, text, purpose, payee, iban, bic, amount, category,
                  info="Umsatz gebucht", creditor_id="", mandate="", e2e=""):
    # 18 columns plus the trailing empty field Sparkasse writes.
    fields = [OWN, day, value_day, text, purpose, creditor_id, mandate, e2e, "", "", "",
              payee, iban, bic, amount, "EUR", info, category]
    return ";".join(fields) + ";"


# December statement: covers every import case.
SPARKASSE_DECEMBER = [
    # 1. PayPal: the merchant is taken from the purpose
    sparkasse_row("05.12.26", "05.12.26", "FOLGELASTSCHRIFT",
                  "1000000000001/PP.0000.PP/. Spotify AB, Ihr Einkauf bei Spotify AB",
                  "PayPal Europe S.a.r.l. et Cie S.C.A", "LU00000000000000000001", "PPLXLUL2",
                  "-9,99", "Freizeit und Unterhaltung",
                  creditor_id="LU00ZZZ0000000000000000001", mandate="AAAAAAAAAAAAA",
                  e2e="1000000000001"),
    # 2. Card payment, mapped bank category
    sparkasse_row("06.12.26", "06.12.26", "KARTENZAHLUNG",
                  "2026-12-05T10:15      Debitk.0 2030-12", "REWE MARKT GMBH",
                  "DE00000000000000000002", "AAAADEAAXXX", "-23,40", "Lebensmittel und Drogerie"),
    # 3. Salary with thousands separator
    sparkasse_row("07.12.26", "07.12.26", "GUTSCHR. UEBERWEISUNG", "Gehalt Dezember",
                  "Muster GmbH", "DE00000000000000000003", "AAAADEAAXXX", "1.250,00",
                  "Einkommen"),
    # 4. Transfer to the user's own credit card account (payee = own name)
    sparkasse_row("08.12.26", "08.12.26", "ONLINE-UEBERWEISUNG", "Kreditkarte ausgleichen",
                  "MAX MUSTERMANN", "LU00000000000000000004", "AAAALULLXXX", "-50,00",
                  "Sonstiges"),
    # 5. Statement-of-account row with amount 0: skipped
    sparkasse_row("01.12.26", "30.11.26", "ABSCHLUSS", "Abrechnung 30.11.2026 siehe Anlage",
                  "", "", "", "0,00", "nicht relevant"),
    # 6. + 7. Two identical purchases on the same day: both are real
    sparkasse_row("09.12.26", "09.12.26", "KARTENZAHLUNG", "2026-12-09T07:30 Debitk.0 2030-12",
                  "Bäckerei Schäfer", "DE00000000000000000005", "AAAADEAAXXX", "-3,20",
                  "Lebensmittel und Drogerie"),
    sparkasse_row("09.12.26", "09.12.26", "KARTENZAHLUNG", "2026-12-09T07:30 Debitk.0 2030-12",
                  "Bäckerei Schäfer", "DE00000000000000000005", "AAAADEAAXXX", "-3,20",
                  "Lebensmittel und Drogerie"),
    # 8. Bank category without a mapping
    sparkasse_row("10.12.26", "10.12.26", "DAUERAUFTRAG", "Miete Dezember",
                  "Hausverwaltung Muster", "DE00000000000000000006", "AAAADEAAXXX", "-1.234,56",
                  "Wohnen"),
    # 9. Account fee: no payee (falls back to the booking text), ignored bank category
    sparkasse_row("11.12.26", "11.12.26", "ABSCHLUSS", "Entgelt Kontofuehrung", "", "", "",
                  "-4,95", "nicht relevant"),
    # 10. Not yet booked: skipped
    sparkasse_row("12.12.26", "12.12.26", "KARTENZAHLUNG", "2026-12-12T15:00 Debitk.0 2030-12",
                  "Café Krümel", "DE00000000000000000007", "AAAADEAAXXX", "-6,80",
                  "Freizeit und Unterhaltung", info="Umsatz vorgemerkt"),
    # 11. Incoming transfer from the user's own account
    sparkasse_row("12.12.26", "12.12.26", "GUTSCHR. UEBERWEISUNG", "Umbuchung",
                  "Max Mustermann", "LU00000000000000000004", "AAAALULLXXX", "200,00",
                  "Sonstiges"),
]

# A later export overlapping the first: rows 6-11 again (10 now booked) plus two new rows.
SPARKASSE_LATER = SPARKASSE_DECEMBER[5:9] + [
    SPARKASSE_DECEMBER[9].replace("Umsatz vorgemerkt", "Umsatz gebucht"),
    SPARKASSE_DECEMBER[10],
    sparkasse_row("13.12.26", "13.12.26", "KARTENZAHLUNG", "2026-12-13T11:00 Debitk.0 2030-12",
                  "dm-drogerie markt", "DE00000000000000000008", "AAAADEAAXXX", "-12,35",
                  "Lebensmittel und Drogerie"),
    sparkasse_row("14.12.26", "14.12.26", "LASTSCHRIFT", "Monatsbeitrag", "FitnessStudio GmbH",
                  "DE00000000000000000009", "AAAADEAAXXX", "-29,90", "Freizeit und Unterhaltung"),
]

ING = """Umsatzanzeige;Datei erstellt am: 15.12.2026 10:00
;Letztes Update: aktuell

IBAN;DE89 3704 0044 0532 0130 00
Kontoname;Girokonto
Bank;ING
Kunde;Max Mustermann
Zeitraum;01.12.2026 - 15.12.2026
Saldo;1.000,00;EUR

Sortierung;Datum absteigend

In der CSV-Datei finden Sie alle bereits gebuchten Umsätze.

Buchung;Wertstellungsdatum;Auftraggeber/Empfänger;Buchungstext;Verwendungszweck;Saldo;Währung;Betrag;Währung
14.12.2026;14.12.2026;REWE Markt GmbH;Lastschrift;REWE SAGT DANKE 12345;1.000,00;EUR;-23,40;EUR
13.12.2026;13.12.2026;Muster GmbH;Gehalt/Rente;Gehalt Dezember;1.023,40;EUR;1.250,00;EUR
12.12.2026;12.12.2026;Bäckerei Schäfer;Lastschrift;Brötchen;-226,60;EUR;-3,20;EUR
"""

DKB = """"Girokonto";"DE89370400440532013000"
""
"Kontostand vom 15.12.2026:";"1.000,00 €"
""
"Buchungsdatum";"Wertstellung";"Status";"Zahlungspflichtige*r";"Zahlungsempfänger*in";"Verwendungszweck";"Umsatztyp";"IBAN";"Betrag (€)";"Gläubiger-ID";"Mandatsreferenz";"Kundenreferenz"
"14.12.26";"14.12.26";"Gebucht";"Max Mustermann";"REWE Markt GmbH";"REWE SAGT DANKE";"Ausgang";"DE00000000000000000002";"-23,40";"";"";""
"13.12.26";"13.12.26";"Gebucht";"Muster GmbH";"Max Mustermann";"Gehalt Dezember";"Eingang";"DE00000000000000000003";"1.250,00";"";"";""
"12.12.26";"12.12.26";"Gebucht";"Max Mustermann";"Hausverwaltung Muster";"Miete Dezember";"Ausgang";"DE00000000000000000006";"-1.000";"";"";""
"15.12.26";"15.12.26";"Vorgemerkt";"Max Mustermann";"Café Krümel";"";"Ausgang";"";"-6,80";"";"";""
"""


def write(name, text, encoding, newline, bom=False):
    data = text.replace("\n", newline).encode(encoding)
    if bom:
        data = b"\xef\xbb\xbf" + data
    (HERE / name).write_bytes(data)


def main():
    december = SPARKASSE_HEADER + "\n" + "\n".join(SPARKASSE_DECEMBER) + "\n"
    later = SPARKASSE_HEADER + "\n" + "\n".join(SPARKASSE_LATER) + "\n"
    # Sparkasse exports are Windows-1252 with CRLF line endings; the UTF-8 copy must import
    # identically.
    write("sparkasse_2026-12.csv", december, "cp1252", "\r\n")
    write("sparkasse_2026-12_utf8.csv", december, "utf-8", "\n")
    write("sparkasse_2026-12_later.csv", later, "cp1252", "\r\n")
    write("ing_2026-12.csv", ING, "cp1252", "\r\n")
    write("dkb_2026-12.csv", DKB, "utf-8", "\n", bom=True)


if __name__ == "__main__":
    main()
