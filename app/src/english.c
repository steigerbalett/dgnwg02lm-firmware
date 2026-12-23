/*
 * English texts for Home Assistant. The gateway speaks German, and the web page
 * exchanges the texts in the browser. Home Assistant shows names and states
 * as they come, so they are exchanged here, with the same table: english.h is
 * made from app/web/en.json.
 */
#include <string.h>
#include "dgw.h"
#include "english.h"		/* texts[][2], TEXTS, VALUES */

struct value { const char *s; int n; };

/* does s..e look like p? {} in p is a value, as short as possible */
static int match(const char *p, const char *s, const char *e, struct value *v)
{
	for (; *p; p++, s++) {
		if (p[0] == '{' && p[1] == '}') {
			v->s = s;
			while (s < e) {
				v->n = ++s - v->s;
				if (match(p + 2, s, e, v + 1))
					return 1;
			}
			return 0;
		}
		if (s == e || *p != *s)
			return 0;
	}
	return s == e;
}

/* a value may be a text too: "{}. Der Router laeuft" */
static int put(char *o, int ol, const char *s, int n)
{
	struct value v[VALUES], *w = v;
	const char *t;
	int i, at = 0;

	for (i = 0; i < TEXTS && !match(texts[i][0], s, s + n, v); i++)
		;
	if (i == TEXTS) {		/* a version, a number, an own name */
		at = n < ol ? n : ol - 1;
		memcpy(o, s, at);
	} else {
		for (t = texts[i][1]; *t && at < ol - 1; t++)
			if (t[0] == '{' && t[1] == '}') {
				at += put(o + at, ol - at, w->s, w->n);
				w++;
				t++;
			} else {
				o[at++] = *t;
			}
	}
	o[at] = 0;
	return at;
}

const char *english(const char *de, char *o, int ol)
{
	put(o, ol, de, strlen(de));
	return o;
}

/* is s this text, in one of the two languages? */
int english_is(const char *s, const char *de)
{
	char en[40];

	return !strcmp(s, de) || !strcmp(s, english(de, en, sizeof(en)));
}
