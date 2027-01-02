#ifndef RK_ZONE_H
#define RK_ZONE_H

#include <stddef.h>
#include <stdint.h>

#include "text.h"

/* Time zones to choose from, by region, each with some places that go by it. What they say is what the IANA time zone database
 * says (2026f); countries do change it now and then. */
enum { ZONES_INDONESIA, ZONES_ASIA, ZONES_EUROPE, ZONES_AFRICA, ZONES_AMERICA, ZONES_PACIFIC, ZONES_REGIONS };

typedef struct {
    const char *name, *tag; /* name: by which it is kept, the official one. tag: what people call it, or NULL */
    int ahead;              /* of Greenwich, in minutes, in winter */
    int region, summer;     /* one of ZONES_; one of the rules in zone.c, or 0: no summer time */
    const char *places[LANG_COUNT];
} zone;

int zone_count(void);
/* Those of a region stand together, from west to east. NULL: there is no such one. */
const zone *zone_at(int i);
/* NULL: none of them. */
const zone *zone_named(const char *name);
/* How far it is ahead of Greenwich at that moment (seconds since 1970), in minutes. In summer that may be an hour more. */
int zone_minutes(const zone *z, int64_t when);
/* "GMT+5:30" */
void zone_text(char *out, size_t size, int minutes);

#endif
