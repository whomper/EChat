/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * country_tab.h - written by tools/mkcountries.py: don't edit it, edit the
 * script and run it again. The countries in English and their ITU-T E.164
 * calling codes, by name (ui/country.c). ct_pool holds every name, NUL after
 * each; ct_name[i] is country i's offset in it, ct_code[i] its code as a
 * number (CT_MAIN: the country a shared code stands for). ct_zone maps
 * EChat's time zones to a country (region offset, city offset, country; an
 * empty city: the whole region).
 */
#define CT_N 245
#define CT_NZONE 97
#define CT_MAIN 0x8000u
#define CT_POOL 3357

static const char ct_pool[CT_POOL] =
	"Afghanistan\0Aland Islands\0Albania\0Algeria\0American Samoa\0Andorra\0Angola\0Anguilla\0"
	"Antigua and Barbuda\0Argentina\0Armenia\0Aruba\0Ascension Island\0Australia\0Austria\0"
	"Azerbaijan\0Bahamas\0Bahrain\0Bangladesh\0Barbados\0Belarus\0Belgium\0Belize\0Benin\0Bermuda\0"
	"Bhutan\0Bolivia\0Bosnia and Herzegovina\0Botswana\0Brazil\0British Indian Ocean Territory\0"
	"British Virgin Islands\0Brunei\0Bulgaria\0Burkina Faso\0Burundi\0Cambodia\0Cameroon\0Canada\0"
	"Cape Verde\0Caribbean Netherlands\0Cayman Islands\0Central African Republic\0Chad\0Chile\0"
	"China\0Christmas Island\0Cocos (Keeling) Islands\0Colombia\0Comoros\0Congo\0Cook Islands\0"
	"Costa Rica\0Cote d'Ivoire\0Croatia\0Cuba\0Curacao\0Cyprus\0Czechia\0"
	"Democratic Republic of the Congo\0Denmark\0Djibouti\0Dominica\0Dominican Republic\0Ecuador\0"
	"Egypt\0El Salvador\0Equatorial Guinea\0Eritrea\0Estonia\0Eswatini\0Ethiopia\0Falkland Islands\0"
	"Faroe Islands\0Fiji\0Finland\0France\0French Guiana\0French Polynesia\0Gabon\0Gambia\0Georgia\0"
	"Germany\0Ghana\0Gibraltar\0Greece\0Greenland\0Grenada\0Guadeloupe\0Guam\0Guatemala\0Guernsey\0"
	"Guinea\0Guinea-Bissau\0Guyana\0Haiti\0Honduras\0Hong Kong\0Hungary\0Iceland\0India\0Indonesia\0"
	"Iran\0Iraq\0Ireland\0Isle of Man\0Israel\0Italy\0Jamaica\0Japan\0Jersey\0Jordan\0Kazakhstan\0"
	"Kenya\0Kiribati\0Kosovo\0Kuwait\0Kyrgyzstan\0Laos\0Latvia\0Lebanon\0Lesotho\0Liberia\0Libya\0"
	"Liechtenstein\0Lithuania\0Luxembourg\0Macau\0Madagascar\0Malawi\0Malaysia\0Maldives\0Mali\0"
	"Malta\0Marshall Islands\0Martinique\0Mauritania\0Mauritius\0Mayotte\0Mexico\0Micronesia\0"
	"Moldova\0Monaco\0Mongolia\0Montenegro\0Montserrat\0Morocco\0Mozambique\0Myanmar\0Namibia\0"
	"Nauru\0Nepal\0Netherlands\0New Caledonia\0New Zealand\0Nicaragua\0Niger\0Nigeria\0Niue\0"
	"Norfolk Island\0North Korea\0North Macedonia\0Northern Mariana Islands\0Norway\0Oman\0Pakistan\0"
	"Palau\0Palestine\0Panama\0Papua New Guinea\0Paraguay\0Peru\0Philippines\0Pitcairn Islands\0"
	"Poland\0Portugal\0Puerto Rico\0Qatar\0Reunion\0Romania\0Russia\0Rwanda\0Saint Barthelemy\0"
	"Saint Helena\0Saint Kitts and Nevis\0Saint Lucia\0Saint Martin\0Saint Pierre and Miquelon\0"
	"Saint Vincent and the Grenadines\0Samoa\0San Marino\0Sao Tome and Principe\0Saudi Arabia\0"
	"Senegal\0Serbia\0Seychelles\0Sierra Leone\0Singapore\0Sint Maarten\0Slovakia\0Slovenia\0"
	"Solomon Islands\0Somalia\0South Africa\0South Korea\0South Sudan\0Spain\0Sri Lanka\0Sudan\0"
	"Suriname\0Svalbard and Jan Mayen\0Sweden\0Switzerland\0Syria\0Taiwan\0Tajikistan\0Tanzania\0"
	"Thailand\0Timor-Leste\0Togo\0Tokelau\0Tonga\0Trinidad and Tobago\0Tristan da Cunha\0Tunisia\0"
	"Turkey\0Turkmenistan\0Turks and Caicos Islands\0Tuvalu\0Uganda\0Ukraine\0United Arab Emirates\0"
	"United Kingdom\0United States\0United States Virgin Islands\0Uruguay\0Uzbekistan\0Vanuatu\0"
	"Vatican City\0Venezuela\0Vietnam\0Wallis and Futuna\0Yemen\0Zambia\0Zimbabwe\0Africa\0America\0"
	"Asia\0Atlantic\0Europe\0Pacific\0US\0Cairo\0Casablanca\0Johannesburg\0Lagos\0Nairobi\0"
	"Anchorage\0Argentina/Buenos_Aires\0Bogota\0Buenos_Aires\0Caracas\0Chicago\0Denver\0Edmonton\0"
	"Halifax\0Havana\0Lima\0Los_Angeles\0Mexico_City\0Montevideo\0Montreal\0New_York\0Phoenix\0"
	"Santiago\0Sao_Paulo\0St_Johns\0Toronto\0Vancouver\0Winnipeg\0Amman\0Bangkok\0Beirut\0Calcutta\0"
	"Chongqing\0Dhaka\0Dubai\0Ho_Chi_Minh\0Hong_Kong\0Jakarta\0Jerusalem\0Karachi\0Kathmandu\0"
	"Katmandu\0Kolkata\0Nicosia\0Riyadh\0Saigon\0Seoul\0Shanghai\0Taipei\0Tashkent\0Tehran\0"
	"Tel_Aviv\0Tokyo\0Azores\0Reykjavik\0\0Amsterdam\0Athens\0Belgrade\0Berlin\0Bratislava\0"
	"Brussels\0Bucharest\0Budapest\0Copenhagen\0Dublin\0Helsinki\0Istanbul\0Kiev\0Kyiv\0Lisbon\0"
	"Ljubljana\0London\0Madrid\0Minsk\0Moscow\0Oslo\0Paris\0Prague\0Riga\0Rome\0Sofia\0Stockholm\0"
	"Tallinn\0Vienna\0Vilnius\0Warsaw\0Zagreb\0Zurich\0Auckland\0Honolulu";

static const unsigned short ct_name[245] = {
	0, 12, 26, 34, 42, 57, 65, 72, 81, 101, 111, 119,
	125, 142, 152, 160, 171, 179, 187, 198, 207, 215, 223, 230,
	236, 244, 251, 259, 282, 291, 298, 329, 352, 359, 368, 381,
	389, 398, 407, 414, 425, 447, 462, 487, 492, 498, 504, 521,
	545, 554, 562, 568, 581, 592, 606, 614, 619, 627, 634, 642,
	675, 683, 692, 701, 720, 728, 734, 746, 764, 772, 780, 789,
	798, 815, 829, 834, 842, 849, 863, 880, 886, 893, 901, 909,
	915, 925, 932, 942, 950, 961, 966, 976, 985, 992, 1006, 1013,
	1019, 1028, 1038, 1046, 1054, 1060, 1070, 1075, 1080, 1088, 1100, 1107,
	1113, 1121, 1127, 1134, 1141, 1152, 1158, 1167, 1174, 1181, 1192, 1197,
	1204, 1212, 1220, 1228, 1234, 1248, 1258, 1269, 1275, 1286, 1293, 1302,
	1311, 1316, 1322, 1339, 1350, 1361, 1371, 1379, 1386, 1397, 1405, 1412,
	1421, 1432, 1443, 1451, 1462, 1470, 1478, 1484, 1490, 1502, 1516, 1528,
	1538, 1544, 1552, 1557, 1572, 1584, 1600, 1625, 1632, 1637, 1646, 1652,
	1662, 1669, 1686, 1695, 1700, 1712, 1729, 1736, 1745, 1757, 1763, 1771,
	1779, 1786, 1793, 1810, 1823, 1845, 1857, 1870, 1896, 1929, 1935, 1946,
	1968, 1981, 1989, 1996, 2007, 2020, 2030, 2043, 2052, 2061, 2077, 2085,
	2098, 2110, 2122, 2128, 2138, 2144, 2153, 2176, 2183, 2195, 2201, 2208,
	2219, 2228, 2237, 2249, 2254, 2262, 2268, 2288, 2305, 2313, 2320, 2333,
	2358, 2365, 2372, 2380, 2401, 2416, 2430, 2459, 2467, 2478, 2486, 2499,
	2509, 2517, 2535, 2541, 2548,
};

static const unsigned short ct_code[245] = {
	0x005d, 0x0166, 0x0163, 0x00d5, 0x0694, 0x0178, 0x00f4, 0x04f0, 0x04f4, 0x0036,
	0x0176, 0x0129, 0x00f7, 0x803d, 0x002b, 0x03e2, 0x04da, 0x03cd, 0x0370, 0x04de,
	0x0177, 0x0020, 0x01f5, 0x00e5, 0x05a1, 0x03cf, 0x024f, 0x0183, 0x010b, 0x0037,
	0x00f6, 0x0504, 0x02a1, 0x0167, 0x00e2, 0x0101, 0x0357, 0x00ed, 0x0001, 0x00ee,
	0x0257, 0x0541, 0x00ec, 0x00eb, 0x0038, 0x0056, 0x003d, 0x003d, 0x0039, 0x010d,
	0x00f2, 0x02aa, 0x01fa, 0x00e1, 0x0181, 0x0035, 0x8257, 0x0165, 0x01a4, 0x00f3,
	0x002d, 0x00fd, 0x06e7, 0x0711, 0x0251, 0x0014, 0x01f7, 0x00f0, 0x0123, 0x0174,
	0x010c, 0x00fb, 0x01f4, 0x012a, 0x02a7, 0x8166, 0x0021, 0x0252, 0x02b1, 0x00f1,
	0x00dc, 0x03e3, 0x0031, 0x00e9, 0x015e, 0x001e, 0x012b, 0x05c1, 0x824e, 0x0687,
	0x01f6, 0x002c, 0x00e0, 0x00f5, 0x0250, 0x01fd, 0x01f8, 0x0354, 0x0024, 0x0162,
	0x005b, 0x003e, 0x0062, 0x03c4, 0x0161, 0x002c, 0x03cc, 0x8027, 0x0754, 0x0051,
	0x002c, 0x03c2, 0x0007, 0x00fe, 0x02ae, 0x017f, 0x03c5, 0x03e4, 0x0358, 0x0173,
	0x03c1, 0x010a, 0x00e7, 0x00da, 0x01a7, 0x0172, 0x0160, 0x0355, 0x0105, 0x0109,
	0x003c, 0x03c0, 0x00df, 0x0164, 0x02b4, 0x0254, 0x00de, 0x00e6, 0x0106, 0x0034,
	0x02b3, 0x0175, 0x0179, 0x03d0, 0x017e, 0x0680, 0x00d4, 0x0102, 0x005f, 0x0108,
	0x02a2, 0x03d1, 0x001f, 0x02af, 0x8040, 0x01f9, 0x00e3, 0x00ea, 0x02ab, 0x02a0,
	0x0352, 0x0185, 0x0686, 0x802f, 0x03c8, 0x005c, 0x02a8, 0x03ca, 0x01fb, 0x02a3,
	0x0253, 0x0033, 0x003f, 0x0040, 0x0030, 0x015f, 0x06fb, 0x03ce, 0x8106, 0x0028,
	0x8007, 0x00fa, 0x024e, 0x8122, 0x074d, 0x06de, 0x024e, 0x01fc, 0x06f8, 0x02ad,
	0x017a, 0x00ef, 0x03c6, 0x00dd, 0x017d, 0x00f8, 0x00e8, 0x0041, 0x06b9, 0x01a5,
	0x0182, 0x02a5, 0x00fc, 0x001b, 0x0052, 0x00d3, 0x0022, 0x005e, 0x00f9, 0x0255,
	0x002f, 0x002e, 0x0029, 0x03c3, 0x0376, 0x03e0, 0x00ff, 0x0042, 0x029e, 0x00e4,
	0x02b2, 0x02a4, 0x074c, 0x0122, 0x00d8, 0x005a, 0x03e1, 0x0671, 0x02b0, 0x0100,
	0x017c, 0x03cb, 0x802c, 0x8001, 0x053c, 0x0256, 0x03e6, 0x02a6, 0x0027, 0x003a,
	0x0054, 0x02a9, 0x03c7, 0x0104, 0x0107,
};

static const unsigned short ct_region[9] = {
	2557, 2564, 2572, 2577, 142, 407, 2586, 2593, 2601,
};

/* region (an index of ct_region), city (an offset in ct_pool), country */
static const struct {
	unsigned char region, country;
	unsigned short city;
} ct_zone[CT_NZONE] = {
	{ 0, 65, 2604 },	/* Africa/Cairo */
	{ 0, 146, 2610 },	/* Africa/Casablanca */
	{ 0, 203, 2621 },	/* Africa/Johannesburg */
	{ 0, 157, 2634 },	/* Africa/Lagos */
	{ 0, 113, 2640 },	/* Africa/Nairobi */
	{ 1, 233, 2648 },	/* America/Anchorage */
	{ 1, 9, 2658 },	/* America/Argentina/Buenos_Aires */
	{ 1, 48, 2681 },	/* America/Bogota */
	{ 1, 9, 2688 },	/* America/Buenos_Aires */
	{ 1, 239, 2701 },	/* America/Caracas */
	{ 1, 233, 2709 },	/* America/Chicago */
	{ 1, 233, 2717 },	/* America/Denver */
	{ 1, 38, 2724 },	/* America/Edmonton */
	{ 1, 38, 2733 },	/* America/Halifax */
	{ 1, 55, 2741 },	/* America/Havana */
	{ 1, 171, 2748 },	/* America/Lima */
	{ 1, 233, 2753 },	/* America/Los_Angeles */
	{ 1, 139, 2765 },	/* America/Mexico_City */
	{ 1, 235, 2777 },	/* America/Montevideo */
	{ 1, 38, 2788 },	/* America/Montreal */
	{ 1, 233, 2797 },	/* America/New_York */
	{ 1, 233, 2806 },	/* America/Phoenix */
	{ 1, 44, 2814 },	/* America/Santiago */
	{ 1, 29, 2823 },	/* America/Sao_Paulo */
	{ 1, 38, 2833 },	/* America/St_Johns */
	{ 1, 38, 2842 },	/* America/Toronto */
	{ 1, 38, 2850 },	/* America/Vancouver */
	{ 1, 38, 2860 },	/* America/Winnipeg */
	{ 2, 111, 2869 },	/* Asia/Amman */
	{ 2, 217, 2875 },	/* Asia/Bangkok */
	{ 2, 120, 2883 },	/* Asia/Beirut */
	{ 2, 100, 2890 },	/* Asia/Calcutta */
	{ 2, 45, 2899 },	/* Asia/Chongqing */
	{ 2, 18, 2909 },	/* Asia/Dhaka */
	{ 2, 231, 2915 },	/* Asia/Dubai */
	{ 2, 240, 2921 },	/* Asia/Ho_Chi_Minh */
	{ 2, 97, 2933 },	/* Asia/Hong_Kong */
	{ 2, 101, 2943 },	/* Asia/Jakarta */
	{ 2, 106, 2951 },	/* Asia/Jerusalem */
	{ 2, 165, 2961 },	/* Asia/Karachi */
	{ 2, 151, 2969 },	/* Asia/Kathmandu */
	{ 2, 151, 2979 },	/* Asia/Katmandu */
	{ 2, 100, 2988 },	/* Asia/Kolkata */
	{ 2, 57, 2996 },	/* Asia/Nicosia */
	{ 2, 192, 3004 },	/* Asia/Riyadh */
	{ 2, 240, 3011 },	/* Asia/Saigon */
	{ 2, 204, 3018 },	/* Asia/Seoul */
	{ 2, 45, 3024 },	/* Asia/Shanghai */
	{ 2, 197, 2020 },	/* Asia/Singapore */
	{ 2, 214, 3033 },	/* Asia/Taipei */
	{ 2, 236, 3040 },	/* Asia/Tashkent */
	{ 2, 102, 3049 },	/* Asia/Tehran */
	{ 2, 106, 3056 },	/* Asia/Tel_Aviv */
	{ 2, 109, 3065 },	/* Asia/Tokyo */
	{ 3, 175, 3071 },	/* Atlantic/Azores */
	{ 3, 99, 3078 },	/* Atlantic/Reykjavik */
	{ 4, 13, 3088 },	/* Australia/ */
	{ 5, 38, 3088 },	/* Canada/ */
	{ 6, 152, 3089 },	/* Europe/Amsterdam */
	{ 6, 85, 3099 },	/* Europe/Athens */
	{ 6, 194, 3106 },	/* Europe/Belgrade */
	{ 6, 82, 3115 },	/* Europe/Berlin */
	{ 6, 199, 3122 },	/* Europe/Bratislava */
	{ 6, 21, 3133 },	/* Europe/Brussels */
	{ 6, 179, 3142 },	/* Europe/Bucharest */
	{ 6, 98, 3152 },	/* Europe/Budapest */
	{ 6, 60, 3161 },	/* Europe/Copenhagen */
	{ 6, 104, 3172 },	/* Europe/Dublin */
	{ 6, 75, 3179 },	/* Europe/Helsinki */
	{ 6, 225, 3188 },	/* Europe/Istanbul */
	{ 6, 230, 3197 },	/* Europe/Kiev */
	{ 6, 230, 3202 },	/* Europe/Kyiv */
	{ 6, 175, 3207 },	/* Europe/Lisbon */
	{ 6, 200, 3214 },	/* Europe/Ljubljana */
	{ 6, 232, 3224 },	/* Europe/London */
	{ 6, 126, 1258 },	/* Europe/Luxembourg */
	{ 6, 206, 3231 },	/* Europe/Madrid */
	{ 6, 133, 1316 },	/* Europe/Malta */
	{ 6, 20, 3238 },	/* Europe/Minsk */
	{ 6, 142, 1405 },	/* Europe/Monaco */
	{ 6, 180, 3244 },	/* Europe/Moscow */
	{ 6, 163, 3251 },	/* Europe/Oslo */
	{ 6, 76, 3256 },	/* Europe/Paris */
	{ 6, 58, 3262 },	/* Europe/Prague */
	{ 6, 119, 3269 },	/* Europe/Riga */
	{ 6, 107, 3274 },	/* Europe/Rome */
	{ 6, 33, 3279 },	/* Europe/Sofia */
	{ 6, 211, 3285 },	/* Europe/Stockholm */
	{ 6, 69, 3295 },	/* Europe/Tallinn */
	{ 6, 14, 3303 },	/* Europe/Vienna */
	{ 6, 125, 3310 },	/* Europe/Vilnius */
	{ 6, 174, 3318 },	/* Europe/Warsaw */
	{ 6, 54, 3325 },	/* Europe/Zagreb */
	{ 6, 212, 3332 },	/* Europe/Zurich */
	{ 7, 154, 3339 },	/* Pacific/Auckland */
	{ 7, 233, 3348 },	/* Pacific/Honolulu */
	{ 8, 233, 3088 },	/* US/ */
};
