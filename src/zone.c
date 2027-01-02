#include "zone.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "util.h"

/* When the clock is put one hour forward for the summer, and back again. */
enum { NONE, EUROPE, NORTH_AMERICA, CHILE, AUSTRALIA, NEW_ZEALAND, ISRAEL, LEBANON, EGYPT };
typedef struct {
    int month, week, day, minutes; /* week: 5 is the last one of the month; day: 0 is a Sunday; minutes: since the beginning of that day */
} change;
static const struct {
    change forward, back; /* by the clock that is right until then */
    bool greenwich;       /* or everywhere at the same moment, by the clock in Greenwich */
} rules[] = {
    [EUROPE] = {{3, 5, 0, 60}, {10, 5, 0, 60}, true},
    [NORTH_AMERICA] = {{3, 2, 0, 120}, {11, 1, 0, 120}, false},
    [CHILE] = {{9, 1, 6, 1440}, {4, 1, 6, 1440}, false},
    [AUSTRALIA] = {{10, 1, 0, 120}, {4, 1, 0, 180}, false},
    [NEW_ZEALAND] = {{9, 5, 0, 120}, {4, 1, 0, 180}, false},
    [ISRAEL] = {{3, 4, 4, 1560}, {10, 5, 0, 120}, false}, /* the night after that Thursday */
    [LEBANON] = {{3, 5, 0, 0}, {10, 5, 0, 0}, false},
    [EGYPT] = {{4, 5, 5, 0}, {10, 5, 4, 1440}, false},
};

#define AT(hours, minutes) ((hours) * 60 + ((hours) < 0 ? -(minutes) : (minutes)))
static const zone zones[] = {
    {"Asia/Jakarta", "WIB", AT(7, 0), ZONES_INDONESIA, NONE, {"Sumatra, Jawa", "Sumatra, Java", "苏门答腊、爪哇", "蘇門答臘、爪哇"}},
    {"Asia/Pontianak", "WIB", AT(7, 0), ZONES_INDONESIA, NONE, {"Kalbar, Kalteng", "Pontianak, Palangka Raya", "坤甸、帕朗卡拉亚", "坤甸、帕朗卡拉亞"}},
    {"Asia/Makassar", "WITA", AT(8, 0), ZONES_INDONESIA, NONE, {"Bali, Nusa Tenggara, Sulawesi", "Bali, Nusa Tenggara, Sulawesi", "巴厘、努沙登加拉、苏拉威西", "峇里、努沙登加拉、蘇拉威西"}},
    /* The one name that isn't official: there it is the same as the one before it. */
    {"Asia/Balikpapan", "WITA", AT(8, 0), ZONES_INDONESIA, NONE, {"Kaltim, Kalsel, Kaltara", "Balikpapan, Banjarmasin", "巴厘巴板、马辰", "峇里巴板、馬辰"}},
    {"Asia/Jayapura", "WIT", AT(9, 0), ZONES_INDONESIA, NONE, {"Maluku, Papua", "Maluku, Papua", "马鲁古、巴布亚", "摩鹿加、巴布亞"}},
    {"Asia/Jerusalem", NULL, AT(2, 0), ZONES_ASIA, ISRAEL, {"Yerusalem", "Jerusalem", "耶路撒冷", "耶路撒冷"}},
    {"Asia/Beirut", NULL, AT(2, 0), ZONES_ASIA, LEBANON, {"Beirut", "Beirut", "贝鲁特", "貝魯特"}},
    {"Asia/Riyadh", NULL, AT(3, 0), ZONES_ASIA, NONE, {"Mekah, Riyadh, Doha", "Mecca, Riyadh, Doha", "麦加、利雅得、多哈", "麥加、利雅德、杜哈"}},
    {"Asia/Tehran", NULL, AT(3, 30), ZONES_ASIA, NONE, {"Teheran", "Tehran", "德黑兰", "德黑蘭"}},
    {"Asia/Dubai", NULL, AT(4, 0), ZONES_ASIA, NONE, {"Dubai, Muskat, Baku", "Dubai, Muscat, Baku", "迪拜、马斯喀特、巴库", "杜拜、馬斯喀特、巴庫"}},
    {"Asia/Kabul", NULL, AT(4, 30), ZONES_ASIA, NONE, {"Kabul", "Kabul", "喀布尔", "喀布爾"}},
    {"Asia/Karachi", NULL, AT(5, 0), ZONES_ASIA, NONE, {"Karachi, Tashkent, Almaty", "Karachi, Tashkent, Almaty", "卡拉奇、塔什干、阿拉木图", "喀拉蚩、塔什干、阿拉木圖"}},
    {"Asia/Kolkata", NULL, AT(5, 30), ZONES_ASIA, NONE, {"Delhi, Mumbai, Kolombo", "Delhi, Mumbai, Colombo", "新德里、孟买、科伦坡", "新德里、孟買、可倫坡"}},
    {"Asia/Kathmandu", NULL, AT(5, 45), ZONES_ASIA, NONE, {"Kathmandu", "Kathmandu", "加德满都", "加德滿都"}},
    {"Asia/Dhaka", NULL, AT(6, 0), ZONES_ASIA, NONE, {"Dhaka, Thimphu, Bishkek", "Dhaka, Thimphu, Bishkek", "达卡、廷布、比什凯克", "達卡、廷布、比斯凱克"}},
    {"Asia/Yangon", NULL, AT(6, 30), ZONES_ASIA, NONE, {"Yangon", "Yangon", "仰光", "仰光"}},
    {"Asia/Bangkok", NULL, AT(7, 0), ZONES_ASIA, NONE, {"Bangkok, Hanoi, Vientiane", "Bangkok, Hanoi, Vientiane", "曼谷、河内、万象", "曼谷、河內、永珍"}},
    {"Asia/Singapore", NULL, AT(8, 0), ZONES_ASIA, NONE, {"Kuala Lumpur, Singapura", "Kuala Lumpur, Singapore", "吉隆坡、新加坡", "吉隆坡、新加坡"}},
    {"Asia/Manila", NULL, AT(8, 0), ZONES_ASIA, NONE, {"Manila", "Manila", "马尼拉", "馬尼拉"}},
    {"Asia/Shanghai", NULL, AT(8, 0), ZONES_ASIA, NONE, {"Beijing, Hong Kong, Taipei", "Beijing, Hong Kong, Taipei", "北京、香港、台北", "北京、香港、台北"}},
    {"Asia/Tokyo", NULL, AT(9, 0), ZONES_ASIA, NONE, {"Tokyo, Seoul, Dili", "Tokyo, Seoul, Dili", "东京、首尔、帝力", "東京、首爾、狄力"}},
    {"Asia/Vladivostok", NULL, AT(10, 0), ZONES_ASIA, NONE, {"Vladivostok", "Vladivostok", "海参崴", "海參崴"}},
    {"Asia/Magadan", NULL, AT(11, 0), ZONES_ASIA, NONE, {"Magadan, Sakhalin", "Magadan, Sakhalin", "马加丹、萨哈林", "馬加丹、薩哈林"}},
    {"Asia/Kamchatka", NULL, AT(12, 0), ZONES_ASIA, NONE, {"Kamchatka", "Kamchatka", "堪察加", "堪察加"}},
    {"Atlantic/Azores", NULL, AT(-1, 0), ZONES_EUROPE, EUROPE, {"Azores", "Azores", "亚速尔群岛", "亞速群島"}},
    {"Atlantic/Reykjavik", NULL, AT(0, 0), ZONES_EUROPE, NONE, {"Reykjavik", "Reykjavik", "雷克雅未克", "雷克雅維克"}},
    {"Europe/London", NULL, AT(0, 0), ZONES_EUROPE, EUROPE, {"London, Dublin, Lisboa", "London, Dublin, Lisbon", "伦敦、都柏林、里斯本", "倫敦、都柏林、里斯本"}},
    {"Europe/Paris", NULL, AT(1, 0), ZONES_EUROPE, EUROPE, {"Paris, Madrid, Roma", "Paris, Madrid, Rome", "巴黎、马德里、罗马", "巴黎、馬德里、羅馬"}},
    {"Europe/Berlin", NULL, AT(1, 0), ZONES_EUROPE, EUROPE, {"Berlin, Amsterdam, Warsawa", "Berlin, Amsterdam, Warsaw", "柏林、阿姆斯特丹、华沙", "柏林、阿姆斯特丹、華沙"}},
    {"Europe/Kaliningrad", NULL, AT(2, 0), ZONES_EUROPE, NONE, {"Kaliningrad", "Kaliningrad", "加里宁格勒", "加里寧格勒"}},
    {"Europe/Athens", NULL, AT(2, 0), ZONES_EUROPE, EUROPE, {"Athena, Helsinki, Kyiv", "Athens, Helsinki, Kyiv", "雅典、赫尔辛基、基辅", "雅典、赫爾辛基、基輔"}},
    {"Europe/Istanbul", NULL, AT(3, 0), ZONES_EUROPE, NONE, {"Istanbul, Ankara", "Istanbul, Ankara", "伊斯坦布尔、安卡拉", "伊斯坦堡、安卡拉"}},
    {"Europe/Moscow", NULL, AT(3, 0), ZONES_EUROPE, NONE, {"Moskwa, Minsk", "Moscow, Minsk", "莫斯科、明斯克", "莫斯科、明斯克"}},
    {"Europe/Samara", NULL, AT(4, 0), ZONES_EUROPE, NONE, {"Samara", "Samara", "萨马拉", "薩馬拉"}},
    {"Atlantic/Cape_Verde", NULL, AT(-1, 0), ZONES_AFRICA, NONE, {"Tanjung Verde", "Cape Verde", "佛得角", "維德角"}},
    {"Africa/Abidjan", NULL, AT(0, 0), ZONES_AFRICA, NONE, {"Accra, Dakar, Casablanca", "Accra, Dakar, Casablanca", "阿克拉、达喀尔、卡萨布兰卡", "阿克拉、達喀爾、卡薩布蘭卡"}},
    {"Africa/Lagos", NULL, AT(1, 0), ZONES_AFRICA, NONE, {"Lagos, Aljir, Tunis", "Lagos, Algiers, Tunis", "拉各斯、阿尔及尔、突尼斯", "拉哥斯、阿爾及爾、突尼斯"}},
    {"Africa/Johannesburg", NULL, AT(2, 0), ZONES_AFRICA, NONE, {"Johannesburg, Tripoli", "Johannesburg, Tripoli", "约翰内斯堡、的黎波里", "約翰尼斯堡、的黎波里"}},
    {"Africa/Cairo", NULL, AT(2, 0), ZONES_AFRICA, EGYPT, {"Kairo", "Cairo", "开罗", "開羅"}},
    {"Africa/Nairobi", NULL, AT(3, 0), ZONES_AFRICA, NONE, {"Nairobi, Addis Ababa", "Nairobi, Addis Ababa", "内罗毕、亚的斯亚贝巴", "奈洛比、阿迪斯阿貝巴"}},
    {"Indian/Mauritius", NULL, AT(4, 0), ZONES_AFRICA, NONE, {"Mauritius, Réunion", "Mauritius, Réunion", "毛里求斯、留尼汪", "模里西斯、留尼旺"}},
    {"Pacific/Honolulu", NULL, AT(-10, 0), ZONES_AMERICA, NONE, {"Honolulu", "Honolulu", "檀香山", "檀香山"}},
    {"America/Anchorage", NULL, AT(-9, 0), ZONES_AMERICA, NORTH_AMERICA, {"Anchorage", "Anchorage", "安克雷奇", "安克拉治"}},
    {"America/Los_Angeles", NULL, AT(-8, 0), ZONES_AMERICA, NORTH_AMERICA, {"Los Angeles, Seattle, Tijuana", "Los Angeles, Seattle, Tijuana", "洛杉矶、西雅图、蒂华纳", "洛杉磯、西雅圖、提華納"}},
    {"America/Phoenix", NULL, AT(-7, 0), ZONES_AMERICA, NONE, {"Phoenix, Vancouver", "Phoenix, Vancouver", "菲尼克斯、温哥华", "鳳凰城、溫哥華"}},
    {"America/Denver", NULL, AT(-7, 0), ZONES_AMERICA, NORTH_AMERICA, {"Denver, Salt Lake City", "Denver, Salt Lake City", "丹佛、盐湖城", "丹佛、鹽湖城"}},
    {"America/Mexico_City", NULL, AT(-6, 0), ZONES_AMERICA, NONE, {"Mexico City, Calgary", "Mexico City, Calgary", "墨西哥城、卡尔加里", "墨西哥城、卡加利"}},
    {"America/Chicago", NULL, AT(-6, 0), ZONES_AMERICA, NORTH_AMERICA, {"Chicago, Houston, Dallas", "Chicago, Houston, Dallas", "芝加哥、休斯敦、达拉斯", "芝加哥、休士頓、達拉斯"}},
    {"America/Bogota", NULL, AT(-5, 0), ZONES_AMERICA, NONE, {"Bogotá, Lima, Winnipeg", "Bogotá, Lima, Winnipeg", "波哥大、利马、温尼伯", "波哥大、利馬、溫尼伯"}},
    {"America/New_York", NULL, AT(-5, 0), ZONES_AMERICA, NORTH_AMERICA, {"New York, Toronto, Miami", "New York, Toronto, Miami", "纽约、多伦多、迈阿密", "紐約、多倫多、邁阿密"}},
    {"America/Caracas", NULL, AT(-4, 0), ZONES_AMERICA, NONE, {"Caracas, La Paz, San Juan", "Caracas, La Paz, San Juan", "加拉加斯、拉巴斯、圣胡安", "卡拉卡斯、拉巴斯、聖胡安"}},
    {"America/Halifax", NULL, AT(-4, 0), ZONES_AMERICA, NORTH_AMERICA, {"Halifax, Bermuda", "Halifax, Bermuda", "哈利法克斯、百慕大", "哈利法克斯、百慕達"}},
    {"America/Santiago", NULL, AT(-4, 0), ZONES_AMERICA, CHILE, {"Santiago", "Santiago", "智利圣地亚哥", "智利聖地牙哥"}},
    {"America/St_Johns", NULL, AT(-3, 30), ZONES_AMERICA, NORTH_AMERICA, {"St. John's", "St. John's", "圣约翰斯", "聖約翰斯"}},
    {"America/Sao_Paulo", NULL, AT(-3, 0), ZONES_AMERICA, NONE, {"São Paulo, Rio de Janeiro", "São Paulo, Rio de Janeiro", "圣保罗、里约热内卢", "聖保羅、里約熱內盧"}},
    {"America/Argentina/Buenos_Aires", NULL, AT(-3, 0), ZONES_AMERICA, NONE, {"Buenos Aires, Montevideo", "Buenos Aires, Montevideo", "布宜诺斯艾利斯", "布宜諾斯艾利斯"}},
    {"America/Nuuk", NULL, AT(-2, 0), ZONES_AMERICA, EUROPE, {"Nuuk", "Nuuk", "努克", "努克"}},
    {"Pacific/Pago_Pago", NULL, AT(-11, 0), ZONES_PACIFIC, NONE, {"Pago Pago", "Pago Pago", "帕果帕果", "巴哥巴哥"}},
    {"Pacific/Tahiti", NULL, AT(-10, 0), ZONES_PACIFIC, NONE, {"Tahiti, Rarotonga", "Tahiti, Rarotonga", "塔希提、拉罗汤加", "大溪地、拉羅東加"}},
    {"Australia/Perth", NULL, AT(8, 0), ZONES_PACIFIC, NONE, {"Perth", "Perth", "珀斯", "伯斯"}},
    {"Australia/Darwin", NULL, AT(9, 30), ZONES_PACIFIC, NONE, {"Darwin", "Darwin", "达尔文", "達爾文"}},
    {"Australia/Adelaide", NULL, AT(9, 30), ZONES_PACIFIC, AUSTRALIA, {"Adelaide", "Adelaide", "阿德莱德", "阿得雷德"}},
    {"Australia/Brisbane", NULL, AT(10, 0), ZONES_PACIFIC, NONE, {"Brisbane, Port Moresby", "Brisbane, Port Moresby", "布里斯班、莫尔兹比港", "布里斯本、摩斯比港"}},
    {"Australia/Sydney", NULL, AT(10, 0), ZONES_PACIFIC, AUSTRALIA, {"Sydney, Melbourne, Hobart", "Sydney, Melbourne, Hobart", "悉尼、墨尔本、霍巴特", "雪梨、墨爾本、荷巴特"}},
    {"Pacific/Noumea", NULL, AT(11, 0), ZONES_PACIFIC, NONE, {"Nouméa, Honiara, Port Vila", "Nouméa, Honiara, Port Vila", "努美阿、霍尼亚拉、维拉港", "努美亞、荷尼阿拉、維拉港"}},
    {"Pacific/Fiji", NULL, AT(12, 0), ZONES_PACIFIC, NONE, {"Fiji, Tuvalu, Nauru", "Fiji, Tuvalu, Nauru", "斐济、图瓦卢、瑙鲁", "斐濟、吐瓦魯、諾魯"}},
    {"Pacific/Auckland", NULL, AT(12, 0), ZONES_PACIFIC, NEW_ZEALAND, {"Auckland, Wellington", "Auckland, Wellington", "奥克兰、惠灵顿", "奧克蘭、威靈頓"}},
    {"Pacific/Tongatapu", NULL, AT(13, 0), ZONES_PACIFIC, NONE, {"Tonga, Samoa", "Tonga, Samoa", "汤加、萨摩亚", "東加、薩摩亞"}},
    {"Pacific/Kiritimati", NULL, AT(14, 0), ZONES_PACIFIC, NONE, {"Kiritimati", "Kiritimati", "圣诞岛", "聖誕島"}},
};

int zone_count(void)
{
    return (int)ARRAY_LEN(zones);
}

const zone *zone_at(int i)
{
    return i >= 0 && i < zone_count() ? &zones[i] : NULL;
}

const zone *zone_named(const char *name)
{
    for (int i = 0; i < zone_count(); ++i)
        if (!strcmp(zones[i].name, name))
            return &zones[i];
    return NULL;
}

/* When that is in this year, in seconds since 1970, by a clock that is so far ahead of Greenwich. */
static int64_t moment(int year, const change *c, int ahead)
{
    int64_t first = days_since_1970(year, c->month, 1);
    int day = (int)((c->day - (first + 4) % 7 + 7) % 7) + (c->week - 1) * 7; /* 1970 began on a Thursday */
    if (first + day >= days_since_1970(year, c->month + 1, 1))
        day -= 7;
    return (first + day) * 86400 + (c->minutes - ahead) * 60;
}

int zone_minutes(const zone *z, int64_t when)
{
    if (z->summer == NONE)
        return z->ahead;
    time_t there = (time_t)(when + z->ahead * 60);
    struct tm t;
    if (!gmtime_r(&there, &t))
        return z->ahead;
    bool greenwich = rules[z->summer].greenwich;
    int64_t forward = moment(t.tm_year + 1900, &rules[z->summer].forward, greenwich ? 0 : z->ahead), back = moment(t.tm_year + 1900, &rules[z->summer].back, greenwich ? 0 : z->ahead + 60);
    bool summer = forward < back ? when >= forward && when < back : when >= forward || when < back; /* in the south it lasts over New Year */
    return z->ahead + (summer ? 60 : 0);
}

void zone_text(char *out, size_t size, int minutes)
{
    int all = abs(minutes);
    char part[8] = "";
    if (all % 60)
        snprintf(part, sizeof(part), ":%02d", all % 60);
    snprintf(out, size, "GMT%s%d%s", minutes < 0 ? "\xE2\x88\x92" : "+", all / 60, part);
}
