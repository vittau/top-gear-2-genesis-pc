/* tg2_message.c — on-screen messages and speech bubbles as vectors at N x
 * (docs/HIGHRES.md §18).
 *
 * The game keeps 26 messages: eleven yellow notices and fifteen speech
 * bubbles. Three alphabets cover them all. A letter is one closed outline, so
 * its black border has no bumps, plus the holes in it. */
#include "tg2_vector.h"

#include <math.h>
#include <string.h>

enum { BLACK = 5, YELLOW = 11, PAPER = 12 };
typedef struct { char letter; float width; float hole[2][4]; float at[MAX_POINTS]; } Glyph;
#define END -1

/* Yellow, tall: ink 6 wide. Rows count from the top down to 5, where the
 * middle bar starts; END-based rows are moved for the shorter texts. */
static const Glyph k_tall[] = {
    {'A', 6, {{2,2,4,5}}, {1,0, 5,0, 6,1, 6,13, 4,13, 4,7, 2,7, 2,13, 0,13, 0,1, END}},
    {'C', 6, {{0}}, {1,0, 5,0, 6,1, 6,3, 4,3, 4,2, 2,2, 2,11, 4,11, 4,10, 6,10, 6,12, 5,13, 1,13, 0,12, 0,1, END}},
    {'E', 6, {{0}}, {0,0, 6,0, 6,2, 2,2, 2,5, 4,5, 4,7, 2,7, 2,11, 6,11, 6,13, 0,13, END}},
    {'F', 6, {{0}}, {0,0, 6,0, 6,2, 2,2, 2,5, 4,5, 4,7, 2,7, 2,13, 0,13, END}},
    {'G', 6, {{0}}, {1,0, 5,0, 6,1, 6,3, 4,3, 4,2, 2,2, 2,11, 4,11, 4,7, 3,7, 3,5, 6,5, 6,12, 5,13, 1,13, 0,12, 0,1, END}},
    {'I', 4, {{0}}, {0,0, 4,0, 4,2, 3,2, 3,11, 4,11, 4,13, 0,13, 0,11, 1,11, 1,2, 0,2, END}},
    {'L', 6, {{0}}, {0,0, 2,0, 2,11, 6,11, 6,13, 0,13, END}},
    {'N', 6, {{0}}, {0,0, 2,0, 2,2.4f, 4,5.6f, 4,0, 6,0, 6,13, 4,13, 4,8.6f, 2,5.4f, 2,13, 0,13, END}},
    {'O', 6, {{2,2,4,11}}, {1,0, 5,0, 6,1, 6,12, 5,13, 1,13, 0,12, 0,1, END}},
    {'P', 6, {{2,2,4,5}}, {0,0, 5,0, 6,1, 6,6, 5,7, 2,7, 2,13, 0,13, END}},
    {'R', 6, {{2,2,4,5}}, {0,0, 5,0, 6,1, 6,5.6f, 5.3f,6.5f, 6,7.4f, 6,13, 4,13, 4,7, 2,7, 2,13, 0,13, END}},
    {'S', 6, {{0}}, {1,0, 5,0, 6,1, 6,3, 4,3, 4,2, 2,2, 2,5, 5,5, 6,6, 6,12, 5,13, 1,13, 0,12, 0,10, 2,10, 2,11, 4,11, 4,7, 1,7, 0,6, 0,1, END}},
    {'T', 6, {{0}}, {0,0, 6,0, 6,2, 4,2, 4,13, 2,13, 2,2, 0,2, END}},
    {'U', 6, {{0}}, {0,0, 2,0, 2,11, 4,11, 4,0, 6,0, 6,12, 5,13, 1,13, 0,12, END}},
    {'V', 6, {{0}}, {0,0, 2,0, 2,10, 4,10, 4,0, 6,0, 6,10.4f, 4,13, 2,13, 0,10.4f, END}},
    {'!', 2, {{0}}, {0,0, 2,0, 2,9, 0,9, END}},
    {'.', 2, {{0}}, {0,11, 2,11, 2,13, 0,13, END}},
    {'1', 6, {{0}}, {2.4f,0, 4,0, 4,11, 6,11, 6,13, 0,13, 0,11, 2,11, 2,3.4f, 1,3.4f, 1,1.4f, END}},
    {'2', 6, {{0}}, {1,0, 5,0, 6,1, 6,4.8f, 2.4f,11, 6,11, 6,13, 0,13, 0,10.8f, 4,4.2f, 4,2, 2,2, 2,3, 0,3, 0,1, END}},
    {'3', 6, {{0}}, {1,0, 5,0, 6,1, 6,5.2f, 5.4f,6, 6,6.8f, 6,12, 5,13, 1,13, 0,12, 0,10, 2,10, 2,11, 4,11, 4,7, 2,7, 2,5, 4,5, 4,2, 2,2, 2,3, 0,3, 0,1, END}},
    {'4', 6, {{0}}, {0,0, 2,0, 2,7, 3,7, 3,5, 5,5, 5,7, 6,7, 6,8.4f, 5,8.4f, 5,13, 3,13, 3,8.4f, 0,8.4f, END}},
    {'5', 6, {{0}}, {0,0, 6,0, 6,2, 2,2, 2,5, 5,5, 6,6, 6,12, 5,13, 1,13, 0,12, 0,10, 2,10, 2,11, 4,11, 4,7, 1,7, 0,6, END}},
    {'6', 6, {{2,7,4,11}}, {2.6f,0, 4.8f,0, 2.8f,5, 5,5, 6,6, 6,12, 5,13, 1,13, 0,12, 0,5.6f, END}},
    {'7', 6, {{0}}, {0,0, 6,0, 6,4, 2,8.6f, 2,13, 0,13, 0,8, 4,3.4f, 4,2, 0,2, END}},
};
/* Yellow, low: ink 6 x 5. */
static const Glyph k_low[] = {
    {'A', 6, {{2,1,4,2}}, {1,0, 5,0, 6,1, 6,5, 4,5, 4,3, 2,3, 2,5, 0,5, 0,1, END}},
    {'B', 6, {{2,1,4,2}, {2,3,4,4}}, {0,0, 5,0, 6,0.9f, 6,1.8f, 5.4f,2.5f, 6,3.2f, 6,4.1f, 5,5, 0,5, END}},
    {'C', 6, {{0}}, {1,0, 5,0, 6,1, 6,2, 4,2, 4,1, 2,1, 2,4, 4,4, 4,3, 6,3, 6,4, 5,5, 1,5, 0,4, 0,1, END}},
    {'F', 6, {{0}}, {0,0, 6,0, 6,1, 2,1, 2,2, 5,2, 5,3, 2,3, 2,5, 0,5, END}},
    {'G', 6, {{0}}, {1,0, 6,0, 6,1, 2,1, 2,4, 4,4, 4,2, 6,2, 6,5, 1,5, 0,4, 0,1, END}},
    {'H', 6, {{0}}, {0,0, 2,0, 2,2, 4,2, 4,0, 6,0, 6,5, 4,5, 4,3, 2,3, 2,5, 0,5, END}},
    {'J', 6, {{0}}, {0,0, 6,0, 6,4, 5,5, 1,5, 0,4, 0,3, 2,3, 2,4, 4,4, 4,1, 0,1, END}},
    {'K', 6, {{0}}, {0,0, 2,0, 2,1.8f, 4,0, 6,0, 6,0.9f, 4.5f,2.5f, 6,4.1f, 6,5, 4,5, 2,3.2f, 2,5, 0,5, END}},
    {'L', 6, {{0}}, {0,0, 2,0, 2,4, 6,4, 6,5, 0,5, END}},
    {'Q', 6, {{2,1,4,3}}, {1,0, 5,0, 6,1, 6,5, 4,5, 4,4, 1,4, 0,3, 0,1, END}},
    {'V', 6, {{0}}, {0,0, 2,0, 2,2.6f, 3,3.6f, 4,2.6f, 4,0, 6,0, 6,3, 4,5, 2,5, 0,3, END}},
    {'W', 6, {{0}}, {0,0, 2,0, 2,2.8f, 3,1.8f, 4,2.8f, 4,0, 6,0, 6,5, 4,5, 3,4, 2,5, 0,5, END}},
    {'X', 6, {{0}}, {0,0, 2,0, 3,1.4f, 4,0, 6,0, 6,1, 4.6f,2.5f, 6,4, 6,5, 4,5, 3,3.6f, 2,5, 0,5, 0,4, 1.4f,2.5f, 0,1, END}},
    {'Z', 6, {{0}}, {0,0, 6,0, 6,1.3f, 3,4, 6,4, 6,5, 0,5, 0,3.7f, 3,1, 0,1, END}},
    {'2', 6, {{0}}, {0,0, 5,0, 6,1, 6,2, 5,3, 2,3, 2,4, 6,4, 6,5, 0,5, 0,3, 1,2, 4,2, 4,1, 0,1, END}},
    {'3', 6, {{0}}, {0,0, 5,0, 6,0.9f, 6,1.8f, 5.4f,2.5f, 6,3.2f, 6,4.1f, 5,5, 0,5, 0,4, 4,4, 4,3, 1,3, 1,2, 4,2, 4,1, 0,1, END}},
    {'4', 6, {{0}}, {0,0, 2,0, 2,3, 3,3, 3,2, 5,2, 5,3, 6,3, 6,4, 5,4, 5,5, 3,5, 3,4, 0,4, END}},
    {'5', 6, {{0}}, {0,0, 6,0, 6,1, 2,1, 2,2, 5,2, 6,3, 6,4, 5,5, 0,5, 0,4, 4,4, 4,3, 0,3, END}},
    {'6', 6, {{2,3,4,4}}, {1,0, 6,0, 6,1, 2,1, 2,2, 5,2, 6,3, 6,4, 5,5, 1,5, 0,4, 0,1, END}},
    {'7', 6, {{0}}, {0,0, 6,0, 6,2, 4,4, 4,5, 2,5, 2,4, 4,1.8f, 4,1, 0,1, END}},
    {'8', 6, {{2,1,4,2}, {2,3,4,4}}, {1,0, 5,0, 6,0.9f, 6,1.7f, 5.2f,2.5f, 6,3.3f, 6,4.1f, 5,5, 1,5, 0,4.1f, 0,3.3f, 0.8f,2.5f, 0,1.7f, 0,0.9f, END}},
    {'9', 6, {{2,1,4,2}}, {1,0, 5,0, 6,1, 6,5, 4,5, 4,3, 1,3, 0,2, 0,1, END}},
    {'-', 6, {{0}}, {0,1, 6,1, 6,2, 0,2, END}},
    {'/', 6, {{0}}, {4.2f,0, 6,0, 6,0.8f, 2,5, 0,5, 0,4.2f, END}},
    {'\'', 6, {{0}}, {2,0, 4,0, 4,1.6f, 3.4f,2.4f, 2,2.4f, END}},
    {':', 6, {{0}}, {2,1, 4,1, 4,2, 2,2, END}},
    {';', 6, {{0}}, {2,3, 4,3, 4,4, 2,4, END}},
    {'?', 6, {{0}}, {0.4f,0, 5,0, 6,1, 6,2, 4,3.2f, 2,3.2f, 2,2, 4,1.8f, 4,1, 0.4f,1, END}},
    {'_', 6, {{0}}, {2,4, 4,4, 4,5, 2,5, END}},
    {'D', 6, {{2,1,4,4}}, {0,0, 5,0, 6,1, 6,4, 5,5, 0,5, END}},
    {'E', 6, {{0}}, {0,0, 6,0, 6,1, 2,1, 2,2, 5,2, 5,3, 2,3, 2,4, 6,4, 6,5, 0,5, END}},
    {'I', 6, {{0}}, {0,0, 6,0, 6,1, 4,1, 4,4, 6,4, 6,5, 0,5, 0,4, 2,4, 2,1, 0,1, END}},
    {'M', 6, {{0}}, {0,0, 2,0, 3,1, 4,0, 6,0, 6,5, 4,5, 4,2.2f, 3,3.2f, 2,2.2f, 2,5, 0,5, END}},
    {'N', 6, {{0}}, {0,0, 2,0, 4,2.4f, 4,0, 6,0, 6,5, 4,5, 2,2.6f, 2,5, 0,5, END}},
    {'O', 6, {{2,1,4,4}}, {1,0, 5,0, 6,1, 6,4, 5,5, 1,5, 0,4, 0,1, END}},
    {'P', 6, {{2,1,4,2}}, {0,0, 5,0, 6,1, 6,2, 5,3, 2,3, 2,5, 0,5, END}},
    {'R', 6, {{2,1,4,2}}, {0,0, 5,0, 6,0.9f, 6,1.8f, 5.4f,2.5f, 6,3.2f, 6,5, 4,5, 4,3, 2,3, 2,5, 0,5, END}},
    {'S', 6, {{0}}, {1,0, 6,0, 6,1, 2,1, 2,2, 5,2, 6,3, 6,4, 5,5, 0,5, 0,4, 4,4, 4,3, 1,3, 0,2, 0,1, END}},
    {'T', 6, {{0}}, {0,0, 6,0, 6,1, 4,1, 4,5, 2,5, 2,1, 0,1, END}},
    {'U', 6, {{0}}, {0,0, 2,0, 2,4, 4,4, 4,0, 6,0, 6,4, 5,5, 1,5, 0,4, END}},
    {'Y', 6, {{0}}, {0,0, 2,0, 2,1.4f, 4,1.4f, 4,0, 6,0, 6,2, 4,3.4f, 4,5, 2,5, 2,3.4f, 0,2, END}},
    {'!', 2, {{0}}, {0,0, 2,0, 2,3, 0,3, END}},
    {'.', 2, {{0}}, {0,4, 2,4, 2,5, 0,5, END}},
    {'+', 6, {{0}}, {2,0, 4,0, 4,2, 6,2, 6,3, 4,3, 4,5, 2,5, 2,3, 0,3, 0,2, 2,2, END}},
    {'1', 6, {{0}}, {2.4f,0, 4,0, 4,4, 6,4, 6,5, 0,5, 0,4, 2,4, 2,2, 1,2, 1,1.2f, END}},
    {'$', 6, {{0}}, {1.2f,0, 5,0, 5,1, 1.8f,1, 1.2f,1.5f, 1.8f,2, 4.2f,2, 5,2.8f, 5,4.2f, 4.2f,5, 0,5, 0,4, 3.4f,4, 4,3.5f, 3.4f,3, 1,3, 0.2f,2.2f, 0.2f,0.8f, END}},
};
/* Black, in the bubbles: ink 5 x 5; small letters are the narrow variants. */
static const Glyph k_ink[] = {
    {'A', 5, {{2,1,3,2}}, {1,0, 4,0, 5,1, 5,5, 3,5, 3,3, 2,3, 2,5, 0,5, 0,1, END}},
    {'B', 5, {{2,1,3,2}, {2,3,3,4}}, {0,0, 4.2f,0, 5,0.8f, 5,1.7f, 4.3f,2.5f, 5,3.3f, 5,4.2f, 4.2f,5, 0,5, END}},
    {'C', 5, {{0}}, {1,0, 4,0, 5,1, 5,2, 3,2, 3,1, 2,1, 2,4, 3,4, 3,3, 5,3, 5,4, 4,5, 1,5, 0,4, 0,1, END}},
    {'D', 5, {{2,1,3,4}}, {0,0, 4,0, 5,1, 5,4, 4,5, 0,5, END}},
    {'E', 5, {{0}}, {0,0, 5,0, 5,1, 2,1, 2,2, 4,2, 4,3, 2,3, 2,4, 5,4, 5,5, 0,5, END}},
    {'G', 5, {{0}}, {1,0, 5,0, 5,1, 2,1, 2,4, 3,4, 3,2, 5,2, 5,5, 1,5, 0,4, 0,1, END}},
    {'H', 5, {{0}}, {0,0, 2,0, 2,2, 3,2, 3,0, 5,0, 5,5, 3,5, 3,3, 2,3, 2,5, 0,5, END}},
    {'I', 2, {{0}}, {0,0, 2,0, 2,5, 0,5, END}},
    {'K', 5, {{0}}, {0,0, 2,0, 2,1.9f, 3,0, 5,0, 4,2.5f, 5,5, 3,5, 2,3.1f, 2,5, 0,5, END}},
    {'L', 5, {{0}}, {0,0, 2,0, 2,4, 5,4, 5,5, 0,5, END}},
    {'l', 4, {{0}}, {0,0, 2,0, 2,4, 4,4, 4,5, 0,5, END}},
    {'M', 6, {{0}}, {0,0, 2,0, 3,1, 4,0, 6,0, 6,5, 4,5, 4,2.2f, 3,3.2f, 2,2.2f, 2,5, 0,5, END}},
    {'N', 6, {{0}}, {0,0, 2,0, 4,2.4f, 4,0, 6,0, 6,5, 4,5, 2,2.6f, 2,5, 0,5, END}},
    {'O', 5, {{2,1,3,4}}, {1,0, 4,0, 5,1, 5,4, 4,5, 1,5, 0,4, 0,1, END}},
    {'P', 5, {{2,1,3,2}}, {0,0, 4,0, 5,1, 5,2, 4,3, 2,3, 2,5, 0,5, END}},
    {'R', 5, {{2,1,3,2}}, {0,0, 4.2f,0, 5,0.8f, 5,1.7f, 4.3f,2.5f, 5,3.3f, 5,5, 3,5, 3,3, 2,3, 2,5, 0,5, END}},
    {'S', 5, {{0}}, {1,0, 5,0, 5,1, 2,1, 2,2, 4,2, 5,3, 5,4, 4,5, 0,5, 0,4, 3,4, 3,3, 1,3, 0,2, 0,1, END}},
    {'T', 6, {{0}}, {0,0, 6,0, 6,1, 4,1, 4,5, 2,5, 2,1, 0,1, END}},
    {'t', 4, {{0}}, {0,0, 4,0, 4,1, 3,1, 3,5, 1,5, 1,1, 0,1, END}},
    {'U', 5, {{0}}, {0,0, 2,0, 2,4, 3,4, 3,0, 5,0, 5,4.4f, 4.4f,5, 0.6f,5, 0,4.4f, END}},
    {'V', 5, {{0}}, {0,0, 2,0, 2,3, 3,3, 3,0, 5,0, 5,3, 3.2f,5, 1.8f,5, 0,3, END}},
    {'Y', 6, {{0}}, {0,0, 2,0, 2,1.4f, 4,1.4f, 4,0, 6,0, 6,2, 4,3.4f, 4,5, 2,5, 2,3.4f, 0,2, END}},
    {'Z', 6, {{0}}, {0,0, 6,0, 6,1.2f, 2.8f,4, 6,4, 6,5, 0,5, 0,3.8f, 3.2f,1, 0,1, END}},
    {'!', 2, {{0}}, {0,0, 2,0, 2,3, 0,3, END}},
    {'.', 2, {{0}}, {0,4, 2,4, 2,5, 0,5, END}},
    {'\'', 2, {{0}}, {0.6f,-0.2f, 2,-0.2f, 1,1.8f, 0,1.8f, END}},
};
typedef struct { const Glyph *glyph; int count; } Face;
#define FACE(g) {g, (int)(sizeof(g) / sizeof *(g))}
static const Face k_faces[] = {FACE(k_tall), FACE(k_low), FACE(k_ink)};
enum { TALL = 0, LOW, INK };

/* Everything within `grow` of a closed outline, its corners kept square where
 * the letter's own are and round where it is chamfered. */
static void grown(Art *a, int colour, const double (*p)[2], int n, double grow, double dx, double dy) {
    for (int i = 0; i < n; ++i) {
        const double *s = p[i], *e = p[(i + 1) % n], *b = p[(i + n - 1) % n];
        double ux = e[0] - s[0], uy = e[1] - s[1], len = hypot(ux, uy), nx = -uy / len * grow, ny = ux / len * grow;
        const double q[4][2] = {{s[0] + dx + nx, s[1] + dy + ny}, {e[0] + dx + nx, e[1] + dy + ny}, {e[0] + dx - nx, e[1] + dy - ny}, {s[0] + dx - nx, s[1] + dy - ny}};
        tg2_art_fill(a, colour, q, 4);
        if ((s[0] == e[0] || s[1] == e[1]) && (s[0] == b[0] || s[1] == b[1])) {
            const double c[4][2] = {{s[0] + dx - grow, s[1] + dy - grow}, {s[0] + dx + grow, s[1] + dy - grow}, {s[0] + dx + grow, s[1] + dy + grow}, {s[0] + dx - grow, s[1] + dy + grow}};
            tg2_art_fill(a, colour, c, 4);
        } else tg2_art_ellipse(a, colour, s[0] + dx, s[1] + dy, grow, grow);
    }
    double q[MAX_POINTS][2];
    for (int i = 0; i < n; ++i) { q[i][0] = p[i][0] + dx; q[i][1] = p[i][1] + dy; }
    tg2_art_fill(a, colour, (const double (*)[2])q, n);
}
/* One pass of a text: 0 its border, 1 the letters. `height` is the ink height
 * of the tall face (13 or 11): the parts above and below the bar shrink. */
static double place_y(double y, int height) {
    if (height == 13) return y;
    return y <= 2 ? y : y < 5 ? 2 + (y - 2) * 2 / 3 : y <= 7 ? y - 1 : y < 10 ? 6 + (y - 7) * 2 / 3 : y - 2;
}
static void letters(Art *a, int face, const char *text, double x, double y, int height, double gap, int pass) {
    for (; *text; ++text) {
        if (*text == ' ') { x += face == TALL ? 8 : 4; continue; }
        const Glyph *g = NULL;
        for (int i = 0; i < k_faces[face].count; ++i) if (k_faces[face].glyph[i].letter == *text) g = &k_faces[face].glyph[i];
        if (!g) continue;
        for (int part = 0; part < (strchr("!?:", *text) ? 2 : 1); ++part) {
            const Glyph *q = g + part;          /* a dot follows its sign */
            double p[MAX_POINTS][2];
            int n = 0;
            for (const float *v = q->at; v[0] != END; v += 2, ++n) {
                p[n][0] = x + v[0]; p[n][1] = y + (face == TALL ? place_y(v[1], height) : v[1]);
            }
            if (!pass) {
                grown(a, BLACK, (const double (*)[2])p, n, 1, 0, 0);
                grown(a, BLACK, (const double (*)[2])p, n, 0.55, 0.45, 1.45);
                continue;
            }
            tg2_art_fill(a, face == INK ? BLACK : YELLOW, (const double (*)[2])p, n);
            for (int h = 0; h < 2; ++h) {
                const float *o = q->hole[h];
                if (o[2] <= 0) continue;
                double top = y + (face == TALL ? place_y(o[1], height) : o[1]), end = y + (face == TALL ? place_y(o[3], height) : o[3]);
                const double c[4][2] = {{x + o[0], top}, {x + o[2], top}, {x + o[2], end}, {x + o[0], end}};
                tg2_art_fill(a, face == INK ? PAPER : BLACK, c, 4);
            }
        }
        x += g->width + gap;
    }
}
static void notice(Art *a, int face, const char *text, double x, double y, int height) {
    for (int pass = 0; pass < 2; ++pass) letters(a, face, text, x, y, height, 2, pass);
}

/* ---- Notices ----------------------------------------------------------- */

/* Two texts share both passes, so one's border never covers the other. */
static void pair(Art *a, int face, const char *one, double x1, double y1, const char *two, double x2, double y2, int height) {
    for (int pass = 0; pass < 2; ++pass) {
        letters(a, face, one, x1, y1, height, 2, pass);
        letters(a, face, two, x2, y2, height, 2, pass);
    }
}
static void draw_race_over(Art *a) { pair(a, TALL, "RACE", 1, 1, "OVER", 41, 1, 13); }
static void draw_laps_left(Art *a) { pair(a, TALL, "LAPS", 1, 1, "LEFT", 41, 1, 11); }
static void draw_final_lap(Art *a) { pair(a, TALL, "FINAL", 1, 1, "LAP", 41, 1, 13); }
static void draw_three(Art *a) { notice(a, TALL, "3", 1, 1, 13); }
static void draw_two(Art *a) { notice(a, TALL, "2", 1, 1, 13); }
static void draw_one(Art *a) { notice(a, TALL, "1", 1, 1, 13); }
static void draw_go(Art *a) { pair(a, TALL, "GO", 1, 1, "!", 18, 1, 13); }
static void draw_nitro_up(Art *a) { pair(a, LOW, "NITRO", 1, 1, "+", 12, 10, 0); notice(a, LOW, "1", 21, 10, 0); }
static void draw_speed_up(Art *a) { pair(a, LOW, "SPEED", 1, 1, "UP", 11, 10, 0); notice(a, LOW, "!", 28, 10, 0); }
static void draw_money_up(Art *a) { 
    notice(a, LOW, "+", 17, 9, 0);
    notice(a, LOW, "$", 0.8, 17, 0);
    P(YELLOW, 2.9f,16.6f, 3.9f,16.6f, 3.9f,22.6f, 2.9f,22.6f);
    pair(a, LOW, "MONEY", 1, 1, "1OOO", 9, 17, 0);
}
static void draw_pause(Art *a) { notice(a, TALL, "PAUSE", 1, 1, 13); }
static void draw_lap2(Art *a) { notice(a, TALL, "2", 1, 1, 11); }
static void draw_lap3(Art *a) { notice(a, TALL, "3", 1, 1, 11); }
static void draw_lap4(Art *a) { notice(a, TALL, "4", 1, 1, 11); }
static void draw_lap5(Art *a) { notice(a, TALL, "5", 1, 1, 11); }
static void draw_lap6(Art *a) { notice(a, TALL, "6", 1, 1, 11); }
static void draw_lap7(Art *a) { notice(a, TALL, "7", 1, 1, 11); }

/* ---- Speech bubbles ---------------------------------------------------- */

/* The balloon: its tail starts at `tail` and leans left, or right. */
static void bubble(Art *a, int tail, int right) {
    double w = a->width, low = a->height > 20 ? 17 : 11, cut = a->height > 20 ? 5 : 2.6;
    for (int pass = 0; pass < 2; ++pass) {
        double g = pass ? 1 : 0, r = cut - g * 0.4, p[40][2];
        int n = 0;
        for (int corner = 0; corner < 4; ++corner)
            for (int k = 0; k < 8; ++k) {
                double t = (corner * 90 + 180 + k * 90 / 7.0) * 0.01745329252;
                double cx = corner == 0 || corner == 3 ? g + r : w - g - r, cy = corner < 2 ? g + r : low - g - r;
                p[n][0] = cx + r * cos(t); p[n++][1] = cy + r * sin(t);
            }
        tg2_art_fill(a, pass ? PAPER : BLACK, (const double (*)[2])p, n);
    }
    /* Drawn leaning left from x = tail; the mirror image for the right. */
    static const float edge[] = {0,-0.9f, 5,-0.9f, 4.9f,1.6f, 3.9f,4, 2,6.2f, -0.6f,7.7f, -4,8, -2.4f,6.7f, -0.7f,4.8f, 0.1f,2.6f, 0,0};
    static const float fill[] = {1.1f,-1.6f, 4,-1.6f, 3.9f,1.4f, 3,3.4f, 1.4f,5.2f, -1.2f,6.8f, 0.2f,5.2f, 1.1f,2.9f, 1.1f,0};
    float v[24];
    for (int pass = 0; pass < 2; ++pass) {
        const float *from = pass ? fill : edge;
        int values = pass ? 18 : 22;
        for (int i = 0; i < values; ++i) v[i] = i & 1 ? (float)low + from[i] : right ? (float)(tail - from[i]) : (float)tail + from[i];
        tg2_art_poly(a, pass ? PAPER : BLACK, v, values);
    }
}
static void say(Art *a, const char *text, double x, double y) { letters(a, INK, text, x, y, 0, 1, 1); }
static void draw_banzai(Art *a) { bubble(a, 6, 0); say(a, "BANZAI", 3, 3); }
static void draw_kick_it(Art *a) { bubble(a, 6, 0); say(a, "KICK", 3, 3); say(a, "It!", 26, 3); }
static void draw_eat_dirt(Art *a) { bubble(a, 8, 0); say(a, "EAT", 11, 3); say(a, "DIRT!!", 7, 9); }
static void draw_lets_go(Art *a) { bubble(a, 8, 0); say(a, "LET", 3, 3); say(a, "'", 22.6, 3); say(a, "S", 26, 3); say(a, "GO!", 9, 9); }
static void draw_road_hog(Art *a) { bubble(a, 8, 0); say(a, "ROAD", 3, 3); say(a, "HOG", 6, 9); }
static void draw_let_her_rip(Art *a) { bubble(a, 8, 0); say(a, "lEt", 3, 3); say(a, "HER", 21, 3); say(a, "RIP!!", 11, 9); }
static void draw_crash_n_burn(Art *a) {
    bubble(a, 8, 0); say(a, "CRASH", 6, 3);
    say(a, "'", 1.8, 8.4); say(a, "N", 4, 9); say(a, "'", 10.6, 8.4); say(a, "BURN", 13, 9);
}
static void draw_yo_bone_head(Art *a) { bubble(a, 8, 0); say(a, "Y", 2, 3); say(a, "O", 8, 3); say(a, "BONE", 15, 3); say(a, "HEAD!!", 6, 9); }
static void draw_ouch(Art *a) { bubble(a, 34, 1); say(a, "OUCH!!!!", 2, 3); }
static void draw_move_it(Art *a) { bubble(a, 32, 1); say(a, "MOVE", 7, 3); say(a, "IT!", 14, 9); }
static void draw_loser(Art *a) { bubble(a, 29, 1); say(a, "LOSER", 3, 3); }
static void draw_burn_rubber(Art *a) { bubble(a, 32, 1); say(a, "BURN", 8, 3); say(a, "RUBBER", 3, 9); }
static void draw_move_over(Art *a) { bubble(a, 27, 1); say(a, "MOVE", 5, 3); say(a, "OVER!!", 3, 9); }
static void draw_eat_my_dust(Art *a) { bubble(a, 32, 1); say(a, "EAT", 3, 3); say(a, "MY", 24, 3); say(a, "DUST!!", 5, 9); }
static void draw_yo_dude(Art *a) { bubble(a, 32, 1); say(a, "YO", 14, 3); say(a, "DUDE!!", 6, 9); }

/* The player's name on the starting grid: twelve 8x8 cells of the low face.
 * The cartridge draws O and 0 alike. */
char tg2_name_letter(unsigned hash) {
    static const char k_letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ123456789!?-/'+:";
    static const unsigned k_hash[] = {
    0xB8E13BBFu, 0x0F83641Eu, 0xFA4C1B33u, 0x22C445E4u, 0xEDC56642u, 0x8B145576u, 0xBD71290Fu, 0xDF6DB96Du,
    0x35481771u, 0x2AAF9211u, 0xF7CCE6A5u, 0x70B530E0u, 0x118AFC2Du, 0x1409DEADu, 0x76CC1533u, 0x7E3AF380u,
    0x9D2072B9u, 0x80BC7CD6u, 0xBA909652u, 0x9949EBE9u, 0xE8903211u, 0x7846BD14u, 0x257A5C2Du, 0x091F9015u,
    0xDE5D5944u, 0x57B92739u, 0x3CC570B9u, 0x41A32CA9u, 0xA5D6D84Du, 0x7B71E180u, 0x5AC4212Fu, 0xA42B9EBCu,
    0x17B4967Eu, 0x8D72531Bu, 0x2A5786D7u, 0xB60CC120u, 0x37CA9E51u, 0xCBC4EA70u, 0x5ACBC4FCu, 0xC688D3D4u,
    0xB90800D1u, 0x0BEEDF78u,};
    for (int i = 0; k_letters[i]; ++i) if (k_hash[i] == hash) return k_letters[i];
    return 0;
}
void tg2_name_draw(Art *a, const char *name) {
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; name[i]; ++i) {
            const char one[2] = {name[i], 0};
            letters(a, LOW, one, i * 8 + (name[i] == '!' ? 3 : 1), 1, 0, 0, pass);
        }
}

const Tg2KnownArt tg2_message_art[TG2_MESSAGE_COUNT] = {
    {72, 16, 0x0C2DA207u, draw_race_over},
    {72, 14, 0x1AE5D0FCu, draw_laps_left},
    {64, 16, 0x606C1023u, draw_final_lap},
    {8, 16, 0x3F8DB5BFu, draw_three},
    {8, 16, 0x38DA5AC2u, draw_two},
    {8, 16, 0x3614A6F8u, draw_one},
    {21, 16, 0xD4A101F4u, draw_go},
    {40, 17, 0x9515E260u, draw_nitro_up},
    {40, 17, 0xA92D98D4u, draw_speed_up},
    {40, 24, 0xF5F6A60Cu, draw_money_up},
    {40, 19, 0x71440F20u, draw_banzai},
    {39, 19, 0xAD6F1F3Au, draw_kick_it},
    {40, 24, 0x4ADB9B64u, draw_eat_dirt},
    {34, 24, 0x54630F9Cu, draw_lets_go},
    {29, 24, 0xF53A7FCFu, draw_road_hog},
    {40, 24, 0x6C89C2F7u, draw_let_her_rip},
    {40, 24, 0x8858B84Bu, draw_crash_n_burn},
    {40, 24, 0xFC04C4B7u, draw_yo_bone_head},
    {40, 19, 0x7F55D434u, draw_ouch},
    {40, 24, 0x08FED12Eu, draw_move_it},
    {35, 19, 0xCB6520D4u, draw_loser},
    {40, 24, 0xC23F3E14u, draw_burn_rubber},
    {35, 24, 0x8F9DD954u, draw_move_over},
    {40, 24, 0xB078EE7Eu, draw_eat_my_dust},
    {40, 24, 0x91D2238Du, draw_yo_dude},
    {8, 14, 0xDCEA6FBCu, draw_lap2},
    {8, 14, 0xDCB811ACu, draw_lap3},
    {8, 14, 0x0EE74E53u, draw_lap4},
    {8, 14, 0x3D5EF733u, draw_lap5},
    {8, 14, 0xF895B345u, draw_lap6},
    {8, 14, 0x4334478Au, draw_lap7},
    {40, 16, 0x609E5570u, draw_pause},
};
