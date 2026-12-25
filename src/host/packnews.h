/* The page "New pixel art": comes up once when this version knows a newer pack than the one the player imported from us. Everything that is said about a
 * pack stands here: for the next one change the lines below, and only them (release/pack-source.txt has its address, size and checksums) */
#pragma once

#define PACK_NEWS_FOR "1d2c057b85fe3a0299857fb5b57c935416f163ed4caa13e8e983c0a0b0477a79"  /* sha256= of the pack these words are about (release/pack-source.txt). Another one there, or "", or no text: no page */
#define PACK_NEWS_TITLE "New pixel art"
#define PACK_NEWS_TEXT "Pixel Mix: Jorsall1's art with the best of the FFLegends pack."
#define PACK_NEWS_TEXT2 "Nine characters use newly found i-mode art."
#define PACK_NEWS_NOTE "Your settings and saves stay."
/* the art sets in it, as their Set.txt says: id, name, version. The player's pack is an older one when a set is missing
 * or has a lower version: a set with changed pictures needs a higher one */
#define PACK_NEWS_SETS {"complete", "FFLegends pack", "1.1.0"}, {"jorsall1", "Jorsall1", "1.1.0"},
/* the packs before v0.8.0 had no Set.txt: pictures drawn for ours that were never changed (custom/art, sha256). All of them must be there, so that a
 * player's own art does not count because it holds one of ours */
#define PACK_NEWS_PICTURES \
    {"btlbg0_0.png", "84020f0deb613fbdfce33cd2f259527d836e9152a0a1736c2663375f3dc672b2"}, \
    {"btlbg12_0.png", "41a1eac02fe1619d69b941c809e7d5188e5919b17b997c25b56001f8100ccf24"}, \
    {"mon50_1.png", "c4b2da314cf06012ed9a39b8f6b96417fb8e1bb086b2bb35ccd98dabe7387d76"}, \
    {"mc55_1.png", "6321754b832ca163a83dd0c2bc533a4917e3d473e03ee973754d2cd3522b4e23"}, \
    {"fldchr148_0.png", "2dc1f3cb98daf06e0392d2f0b8404e49b5e6c6e3227676df4465a9168b02b2a5"},

int packnews_due(void);     /* 1 = the player's art is an older pack of ours, and this pack was not offered in this data folder yet */
void packnews_asked(void);  /* the page is shown: never again for this pack */
