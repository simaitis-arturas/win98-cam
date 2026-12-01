/* yuy2.h - pictures from YUY2 frames (w x h, 2 bytes a pixel, Y0 U Y1 V) */
#ifndef YUY2_H
#define YUY2_H

/* YUY2 -> 24-bit BMP file image; returns its size (out must hold yuy2_bmp_size) */
unsigned long yuy2_bmp_size(unsigned w, unsigned h);
unsigned long yuy2_to_bmp(const unsigned char *yuy2, unsigned w, unsigned h, unsigned char *out);

/* RGB24 as a DIB: B,G,R per pixel, bottom row first, rows padded to 4 bytes */
unsigned long yuy2_rgb24_size(unsigned w, unsigned h);
void yuy2_to_rgb24(const unsigned char *yuy2, unsigned w, unsigned h, unsigned char *out);
/* I420: the Y plane, then U (Cb) and V (Cr) at half width and height */
unsigned long yuy2_i420_size(unsigned w, unsigned h);
void yuy2_to_i420(const unsigned char *yuy2, unsigned w, unsigned h, unsigned char *out);

#endif
