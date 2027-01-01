#ifndef RK_AUTOEQ_H
#define RK_AUTOEQ_H

#include <stdbool.h>

#include "eq.h"

/* Curves made elsewhere, for these headphones: AutoEQ writes them as text, either "ParametricEQ.txt" with filters, or
 * "GraphicEQ" with a list of points. They lie in eq/ on the card, and each one is another choice in the equalizer. */
#define AUTOEQ_MOST 24

/* Looks at <root>/eq; root may be NULL. A file that says nothing is left out. */
void autoeq_scan(const char *root);
void autoeq_stop(void);
int autoeq_count(void);
/* The file's name without ".txt". */
const char *autoeq_name(int i);
/* False when it has no filter at all. */
bool autoeq_curve(int i, eq_curve *out);

#endif
