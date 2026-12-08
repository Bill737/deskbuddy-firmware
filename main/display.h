#pragma once

typedef enum {
    FACE_OPEN,    /* 睜眼 */
    FACE_BLINK,   /* 眨眼 */
    FACE_DETECT,  /* 閉眼、嘴往下 */
    FACE_NORMAL,  /* 睜眼、一字嘴 */
    FACE_HAPPY,   /* 睜眼笑 */
    FACE_SAD,     /* 睜眼、嘴往下 */
    FACE_TALK     /* 睜眼、嘴巴開合（高度 = mouth_h）*/
} face_t;

void display_init(void);
void display_show(face_t f, int mouth_h);
