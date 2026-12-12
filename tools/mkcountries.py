#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""Write ui/country_tab.h, the sign-in dialog's countries (ui/country.c):
each country's name in English and its calling code, from the table below.

The table is facts, written out here by hand: the country and territory
names in common English use and the calling codes the ITU-T assigns under
Recommendation E.164 (the ITU's "List of ITU-T Recommendation E.164 assigned
country codes", as Wikipedia's "List of country calling codes" also gives
them). No other program's data is copied (not libphonenumber's): a name and
its code are facts, not anyone's expression.

  - A code shared by several countries (+1 for the North American Numbering
    Plan, +7 for Russia and Kazakhstan, +44 for the UK and the Crown
    Dependencies...) is listed under each one; one of them, marked "*", is
    the one a number's code alone stands for.
  - In +1, a country of the Caribbean or the Pacific is listed with its area
    code (Jamaica 1876, shown "+1 876"): that is the start of every number
    there, and what the dialog puts before the number.
  - Names are plain ASCII, as the Atari's character set shows them all
    ("Cote d'Ivoire", "Curacao", "Reunion").

The output is compact (the program must fit a 4 MB Falcon): one pool of
names, and for each country a 16-bit offset into it and its code as a
16-bit number (a code never starts with 0, so the digits come back from the
number; bit 15 marks the one a shared code stands for). The time zones
EChat knows (common/src/tz.c) map to their country for the default.

    python3 tools/mkcountries.py            write ui/country_tab.h
    python3 tools/mkcountries.py --check    1 if the file isn't what it would write
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "ui", "country_tab.h")

# name, code (digits; "*" after it: the one a shared code stands for)
COUNTRIES = """
Afghanistan 93
Aland Islands 358
Albania 355
Algeria 213
American Samoa 1684
Andorra 376
Angola 244
Anguilla 1264
Antigua and Barbuda 1268
Argentina 54
Armenia 374
Aruba 297
Ascension Island 247
Australia 61*
Austria 43
Azerbaijan 994
Bahamas 1242
Bahrain 973
Bangladesh 880
Barbados 1246
Belarus 375
Belgium 32
Belize 501
Benin 229
Bermuda 1441
Bhutan 975
Bolivia 591
Bosnia and Herzegovina 387
Botswana 267
Brazil 55
British Indian Ocean Territory 246
British Virgin Islands 1284
Brunei 673
Bulgaria 359
Burkina Faso 226
Burundi 257
Cambodia 855
Cameroon 237
Canada 1
Cape Verde 238
Caribbean Netherlands 599
Cayman Islands 1345
Central African Republic 236
Chad 235
Chile 56
China 86
Christmas Island 61
Cocos (Keeling) Islands 61
Colombia 57
Comoros 269
Congo 242
Cook Islands 682
Costa Rica 506
Cote d'Ivoire 225
Croatia 385
Cuba 53
Curacao 599*
Cyprus 357
Czechia 420
Democratic Republic of the Congo 243
Denmark 45
Djibouti 253
Dominica 1767
Dominican Republic 1809
Ecuador 593
Egypt 20
El Salvador 503
Equatorial Guinea 240
Eritrea 291
Estonia 372
Eswatini 268
Ethiopia 251
Falkland Islands 500
Faroe Islands 298
Fiji 679
Finland 358*
France 33
French Guiana 594
French Polynesia 689
Gabon 241
Gambia 220
Georgia 995
Germany 49
Ghana 233
Gibraltar 350
Greece 30
Greenland 299
Grenada 1473
Guadeloupe 590*
Guam 1671
Guatemala 502
Guernsey 44
Guinea 224
Guinea-Bissau 245
Guyana 592
Haiti 509
Honduras 504
Hong Kong 852
Hungary 36
Iceland 354
India 91
Indonesia 62
Iran 98
Iraq 964
Ireland 353
Isle of Man 44
Israel 972
Italy 39*
Jamaica 1876
Japan 81
Jersey 44
Jordan 962
Kazakhstan 7
Kenya 254
Kiribati 686
Kosovo 383
Kuwait 965
Kyrgyzstan 996
Laos 856
Latvia 371
Lebanon 961
Lesotho 266
Liberia 231
Libya 218
Liechtenstein 423
Lithuania 370
Luxembourg 352
Macau 853
Madagascar 261
Malawi 265
Malaysia 60
Maldives 960
Mali 223
Malta 356
Marshall Islands 692
Martinique 596
Mauritania 222
Mauritius 230
Mayotte 262
Mexico 52
Micronesia 691
Moldova 373
Monaco 377
Mongolia 976
Montenegro 382
Montserrat 1664
Morocco 212
Mozambique 258
Myanmar 95
Namibia 264
Nauru 674
Nepal 977
Netherlands 31
New Caledonia 687
New Zealand 64*
Nicaragua 505
Niger 227
Nigeria 234
Niue 683
Norfolk Island 672
North Korea 850
North Macedonia 389
Northern Mariana Islands 1670
Norway 47*
Oman 968
Pakistan 92
Palau 680
Palestine 970
Panama 507
Papua New Guinea 675
Paraguay 595
Peru 51
Philippines 63
Pitcairn Islands 64
Poland 48
Portugal 351
Puerto Rico 1787
Qatar 974
Reunion 262*
Romania 40
Russia 7*
Rwanda 250
Saint Barthelemy 590
Saint Helena 290*
Saint Kitts and Nevis 1869
Saint Lucia 1758
Saint Martin 590
Saint Pierre and Miquelon 508
Saint Vincent and the Grenadines 1784
Samoa 685
San Marino 378
Sao Tome and Principe 239
Saudi Arabia 966
Senegal 221
Serbia 381
Seychelles 248
Sierra Leone 232
Singapore 65
Sint Maarten 1721
Slovakia 421
Slovenia 386
Solomon Islands 677
Somalia 252
South Africa 27
South Korea 82
South Sudan 211
Spain 34
Sri Lanka 94
Sudan 249
Suriname 597
Svalbard and Jan Mayen 47
Sweden 46
Switzerland 41
Syria 963
Taiwan 886
Tajikistan 992
Tanzania 255
Thailand 66
Timor-Leste 670
Togo 228
Tokelau 690
Tonga 676
Trinidad and Tobago 1868
Tristan da Cunha 290
Tunisia 216
Turkey 90
Turkmenistan 993
Turks and Caicos Islands 1649
Tuvalu 688
Uganda 256
Ukraine 380
United Arab Emirates 971
United Kingdom 44*
United States 1*
United States Virgin Islands 1340
Uruguay 598
Uzbekistan 998
Vanuatu 678
Vatican City 39
Venezuela 58
Vietnam 84
Wallis and Futuna 681
Yemen 967
Zambia 260
Zimbabwe 263
"""

# the time zones EChat knows (common/src/tz.c's IANA names) and their
# country; a region alone ("US/") stands for every zone in it
ZONES = """
Africa/Cairo Egypt
Africa/Casablanca Morocco
Africa/Johannesburg South Africa
Africa/Lagos Nigeria
Africa/Nairobi Kenya
America/Anchorage United States
America/Argentina/Buenos_Aires Argentina
America/Bogota Colombia
America/Buenos_Aires Argentina
America/Caracas Venezuela
America/Chicago United States
America/Denver United States
America/Edmonton Canada
America/Halifax Canada
America/Havana Cuba
America/Lima Peru
America/Los_Angeles United States
America/Mexico_City Mexico
America/Montevideo Uruguay
America/Montreal Canada
America/New_York United States
America/Phoenix United States
America/Santiago Chile
America/Sao_Paulo Brazil
America/St_Johns Canada
America/Toronto Canada
America/Vancouver Canada
America/Winnipeg Canada
Asia/Amman Jordan
Asia/Bangkok Thailand
Asia/Beirut Lebanon
Asia/Calcutta India
Asia/Chongqing China
Asia/Dhaka Bangladesh
Asia/Dubai United Arab Emirates
Asia/Ho_Chi_Minh Vietnam
Asia/Hong_Kong Hong Kong
Asia/Jakarta Indonesia
Asia/Jerusalem Israel
Asia/Karachi Pakistan
Asia/Kathmandu Nepal
Asia/Katmandu Nepal
Asia/Kolkata India
Asia/Nicosia Cyprus
Asia/Riyadh Saudi Arabia
Asia/Saigon Vietnam
Asia/Seoul South Korea
Asia/Shanghai China
Asia/Singapore Singapore
Asia/Taipei Taiwan
Asia/Tashkent Uzbekistan
Asia/Tehran Iran
Asia/Tel_Aviv Israel
Asia/Tokyo Japan
Atlantic/Azores Portugal
Atlantic/Reykjavik Iceland
Australia/ Australia
Canada/ Canada
Europe/Amsterdam Netherlands
Europe/Athens Greece
Europe/Belgrade Serbia
Europe/Berlin Germany
Europe/Bratislava Slovakia
Europe/Brussels Belgium
Europe/Bucharest Romania
Europe/Budapest Hungary
Europe/Copenhagen Denmark
Europe/Dublin Ireland
Europe/Helsinki Finland
Europe/Istanbul Turkey
Europe/Kiev Ukraine
Europe/Kyiv Ukraine
Europe/Lisbon Portugal
Europe/Ljubljana Slovenia
Europe/London United Kingdom
Europe/Luxembourg Luxembourg
Europe/Madrid Spain
Europe/Malta Malta
Europe/Minsk Belarus
Europe/Monaco Monaco
Europe/Moscow Russia
Europe/Oslo Norway
Europe/Paris France
Europe/Prague Czechia
Europe/Riga Latvia
Europe/Rome Italy
Europe/Sofia Bulgaria
Europe/Stockholm Sweden
Europe/Tallinn Estonia
Europe/Vienna Austria
Europe/Vilnius Lithuania
Europe/Warsaw Poland
Europe/Zagreb Croatia
Europe/Zurich Switzerland
Pacific/Auckland New Zealand
Pacific/Honolulu United States
US/ United States
"""


def countries():
    out = []
    for line in COUNTRIES.strip().splitlines():
        name, code = line.rsplit(" ", 1)
        main = code.endswith("*")
        code = code.rstrip("*")
        assert name.isascii() and code.isdigit() and code[0] != "0", line
        out.append((name, int(code), main))
    out.sort(key=lambda c: c[0].lower())
    names = [c[0] for c in out]
    assert len(set(names)) == len(names), "a name twice"
    # each shared code has one country it stands for
    by = {}
    for n, c, m in out:
        by.setdefault(c, []).append((n, m))
    for c, l in by.items():
        mains = sum(1 for _, m in l if m)
        assert mains == (1 if len(l) > 1 else 0), "code %d: %s" % (c, l)
    return out


def zones(names):
    out = []
    for line in ZONES.strip().splitlines():
        zone, country = line.split(" ", 1)
        region, city = zone.split("/", 1)
        out.append((region, city, names.index(country)))
    return out


def c_str(s):
    return s.replace("\\", "\\\\").replace('"', '\\"')


def render():
    cs = countries()
    names = [c[0] for c in cs]
    zs = zones(names)
    regions = sorted(set(z[0] for z in zs))
    pool, off = [], {}

    def put(s):
        if s not in off:
            off[s] = sum(len(p) + 1 for p in pool)
            pool.append(s)
        return off[s]
    noff = [put(n) for n in names]
    roff = [put(r) for r in regions]
    zoff = [put(z[1]) for z in zs]
    size = sum(len(p) + 1 for p in pool)
    assert size < 65536 and len(cs) < 256 and len(regions) < 256
    L = []
    L.append("/* SPDX-License-Identifier: GPL-2.0-or-later")
    L.append(" * Copyright (C) 2026 AERA | Erez Yaary */")
    L.append("/*")
    L.append(" * country_tab.h - written by tools/mkcountries.py: don't edit it, edit the")
    L.append(" * script and run it again. The countries in English and their ITU-T E.164")
    L.append(" * calling codes, by name (ui/country.c). ct_pool holds every name, NUL after")
    L.append(" * each; ct_name[i] is country i's offset in it, ct_code[i] its code as a")
    L.append(" * number (CT_MAIN: the country a shared code stands for). ct_zone maps")
    L.append(" * EChat's time zones to a country (region offset, city offset, country; an")
    L.append(" * empty city: the whole region).")
    L.append(" */")
    L.append("#define CT_N %d" % len(cs))
    L.append("#define CT_NZONE %d" % len(zs))
    L.append("#define CT_MAIN 0x8000u")
    L.append("#define CT_POOL %d" % size)
    L.append("")
    L.append("static const char ct_pool[CT_POOL] =")
    line = ""
    for p in pool:
        piece = c_str(p) + "\\0"
        if len(line) + len(piece) > 96:
            L.append('\t"%s"' % line)
            line = ""
        line += piece
    # the last NUL is the string's own
    assert line.endswith("\\0")
    L.append('\t"%s";' % line[:-2])
    L.append("")

    def nums(name, ctype, vals, per=12):
        L.append("static const %s %s[%d] = {" % (ctype, name, len(vals)))
        for i in range(0, len(vals), per):
            L.append("\t" + ", ".join(str(v) for v in vals[i:i + per]) + ",")
        L.append("};")
        L.append("")
    nums("ct_name", "unsigned short", noff)
    nums("ct_code", "unsigned short", [("0x%04x" % (c | (0x8000 if m else 0))) for _, c, m in cs], 10)
    nums("ct_region", "unsigned short", roff)
    L.append("/* region (an index of ct_region), city (an offset in ct_pool), country */")
    L.append("static const struct {")
    L.append("\tunsigned char region, country;")
    L.append("\tunsigned short city;")
    L.append("} ct_zone[CT_NZONE] = {")
    for (r, c, k), o in zip(zs, zoff):
        L.append("\t{ %d, %d, %d },\t/* %s/%s */" % (regions.index(r), k, o, r, c))
    L.append("};")
    return "\n".join(L) + "\n", len(cs), size


def main():
    text, n, size = render()
    if "--check" in sys.argv:
        same = os.path.exists(OUT) and open(OUT, newline="").read() == text
        print("ui/country_tab.h %s" % ("as written" if same else "differs"))
        sys.exit(0 if same else 1)
    with open(OUT, "w", newline="") as f:
        f.write(text)
    print("ui/country_tab.h: %d countries, a pool of %d bytes" % (n, size))


main()
