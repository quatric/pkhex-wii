#ifndef EDITORS_H
#define EDITORS_H
/* The editing screens. Each one runs until the user backs out; changes are made in the loaded save at once and written
 * to the card / drive only by Save. */
#include "save.h"

void ed_trainer(pksave_t *s);
void ed_boxes(pksave_t *s);      /* party and boxes, with the Pokemon editor */
void ed_bag(pksave_t *s);        /* Colosseum and XD */
void ed_slots(pksave_t *s);      /* Battle Revolution's four save slots */
void ed_summary(const pksave_t *s);
#endif
