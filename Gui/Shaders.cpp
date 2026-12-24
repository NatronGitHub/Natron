/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 * (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
 *
 * Natron is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Natron is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Shaders.h"

#include <stdexcept>

NATRON_NAMESPACE_ENTER

const char* fragRGB =
    "uniform sampler2D Tex;\n"
    "uniform float gain;\n"
    "uniform float offset;\n"
    "uniform int lut;\n"
    "uniform float gamma;\n"
    "uniform float ditherAmplitude;\n" // one quantisation step of the framebuffer, 0 to disable
    "\n"
    "float linear_to_srgb(float c) {\n"
    "    return (c<=0.0031308) ? (12.92*c) : (((1.0+0.055)*pow(c,1.0/2.4))-0.055);\n"
    "}\n"
    "float linear_to_rec709(float c) {"
    "    return (c<0.0181) ? (4.500*c) : (1.0993*pow(c,0.45) - 0.0993);\n"
    "}\n"
    "float linear_to_bt1886(float c) {"
    "    return pow(c,1.0/2.4);\n"
    "}\n"
    "void main() {\n"
    "    vec4 color_tmp = texture2D(Tex,gl_TexCoord[0].st);\n"
    "    // negative values are 0, as on the CPU (Color::Lut, GammaLut): pow() of a negative value is undefined\n"
    "    color_tmp.rgb = max((color_tmp.rgb * gain) + offset, 0.0);\n"
    "    if (lut == 0) { // srgb\n"
// << TO SRGB
    "       color_tmp.r = linear_to_srgb(color_tmp.r);\n"
    "       color_tmp.g = linear_to_srgb(color_tmp.g);\n"
    "       color_tmp.b = linear_to_srgb(color_tmp.b);\n"
// << END TO SRGB
    "   } else if (lut == 2) { // Rec 709\n"
// << TO REC 709
    "       color_tmp.r = linear_to_rec709(color_tmp.r);\n"
    "       color_tmp.g = linear_to_rec709(color_tmp.g);\n"
    "       color_tmp.b = linear_to_rec709(color_tmp.b);\n"
// << END TO REC 709
    "   } else if (lut == 3) { // BT1886\n"
// << TO BT1886
    "       color_tmp.r = linear_to_bt1886(color_tmp.r);\n"
    "       color_tmp.g = linear_to_bt1886(color_tmp.g);\n"
    "       color_tmp.b = linear_to_bt1886(color_tmp.b);\n"
// << END TO BT1886
    "   }\n"
    "   if (gamma <= 0.) {\n"
    "       color_tmp.r = (color_tmp.r >= 1.) ? 1. : 0.;\n"
    "       color_tmp.g = (color_tmp.g >= 1.) ? 1. : 0.;\n"
    "       color_tmp.b = (color_tmp.b >= 1.) ? 1. : 0.;\n"
    "   } else {\n"
    "       color_tmp.r = pow(color_tmp.r, 1./gamma);\n"
    "       color_tmp.g = pow(color_tmp.g, 1./gamma);\n"
    "       color_tmp.b = pow(color_tmp.b, 1./gamma);\n"
    "   }\n"
// << DITHER
// The framebuffer has a few bits per channel (8 for the QOpenGLWidget FBO), so a
// smooth gradient shows bands. Add +/- half a quantisation step of noise after the
// display transform, just before quantisation (8-bit textures are dithered on the CPU
// instead, see scaleToTexture8bits_generic()). The noise is interleaved gradient noise
// (Jimenez 2014) of the window coordinates: it is uniform, cheap, and constant in time,
// so it does not flicker during playback. Values exactly on a level are left unchanged.
    "   float noise = fract( 52.9829189 * fract( dot( gl_FragCoord.xy, vec2(0.06711056, 0.00583715) ) ) );\n"
    "   color_tmp.rgb += (noise - 0.5) * ditherAmplitude;\n"
// << END DITHER
    "	gl_FragColor = color_tmp;\n"
    "}\n"
;
const char* vertRGB =
    "void main()\n"
    "{\n"
    "   gl_TexCoord[0] = gl_MultiTexCoord0;"
    "	gl_Position = ftransform();\n"
    "}\n"
    "\n"
;

/*There's a black texture used for when the user disconnect the viewer
   It's not just a shader,because we still need coordinates feedback.
 */
const char* blackFrag =
    "uniform sampler2D Tex;\n"
    "void main()\n"
    "{\n"
    "    gl_FragColor = texture2D(Tex,gl_TexCoord[0].st);\n"
    "}\n";
const char *histogramComputation_frag =
    "#extension GL_ARB_texture_rectangle : enable\n"
    "uniform sampler2DRect Tex;\n"
    "uniform int channel;\n"
    "void main()\n"
    "{\n"
    "    gl_FragColor = vec4(1.0,0.0,0.0,1.0);\n"
    "}\n"
;
const char *histogramComputationVertex_vert =
    "#extension GL_ARB_texture_rectangle : enable\n"
    "uniform sampler2DRect Tex;\n"
    "uniform int channel;\n"
    "attribute vec2 TexCoord;\n"
    "void main()\n"
    "{\n"
    "\n"
    "    vec4 c = texture2DRect(Tex, TexCoord.xy  );\n"
    "\n"
    "    float sel = 0.0;\n"
    "    if(channel == 0){ // luminance\n"
    "     sel = 0.299*c.r + 0.587*c.g +0.114*c.b;\n"
    "    }else if(channel == 1){ // red\n"
    "            sel = c.r;\n"
    "    }else if(channel == 2){ //green\n"
    "            sel = c.g;\n"
    "    }else if(channel == 3){ // blue\n"
    "            sel = c.b;\n"
    "    }else if(channel == 4){ // alpha\n"
    "            sel = c.a;\n"
    "    }\n"
    "    clamp(sel, 0.0, 1.0);\n"
    "// set new point position to the color intensity in [-1.0,1.0] interval\n"
    "// as this is homogeneous coord. clip space\n"
    "    gl_Position.x =(2.0-4.0/257.0)*sel-1.0+2.0/257.0;\n"
    "    gl_Position.y = 0.0;\n"
    "    gl_Position.z = 0.0;\n"
    "}\n"
;
const char *histogramRendering_frag =
    "#extension GL_ARB_texture_rectangle : enable\n"
    "uniform sampler2DRect HistogramTex;\n"
    "uniform sampler2DRect MaximumRedTex;\n"
    "uniform sampler2DRect MaximumGreenTex;\n"
    "uniform sampler2DRect MaximumBlueTex;\n"
    "uniform int channel;\n"
    "void main()\n"
    "{\n"
    "	if(channel == 0){\n"
    "		gl_FragColor =vec4(0.8,0.8,0.8,0.8);\n"
    "	}else if(channel == 1){\n"
    "		gl_FragColor =vec4(1.0,0.0,0.0,0.8);\n"
    "	}else if(channel == 2){\n"
    "		gl_FragColor =vec4(0.0,1.0,0.0,0.8);\n"
    "	}else if(channel == 3){\n"
    "		gl_FragColor =vec4(0.0,0.0,1.0,0.8);\n"
    "	}\n"
    "   \n"
    "}\n"
;
const char *histogramRenderingVertex_vert =
    "#extension GL_ARB_texture_rectangle : enable\n"
    "uniform sampler2DRect HistogramTex;\n"
    "uniform sampler2DRect MaximumRedTex;\n"
    "uniform sampler2DRect MaximumGreenTex;\n"
    "uniform sampler2DRect MaximumBlueTex;\n"
    "uniform int channel;\n"
    "attribute vec3 TexCoord;\n"
    "void main()\n"
    "{\n"
    "\n"
    "    vec4 c = texture2DRect(HistogramTex, TexCoord.xy  );\n"
    "	float bottom = TexCoord.z;\n"
    "	float maximum = 0.0;\n"
    "	float maximumRed = texture2DRect(MaximumRedTex,vec2(0.0,0.0)).r;\n"
    "	float maximumGreen = texture2DRect(MaximumGreenTex,vec2(0.0,0.0)).r;\n"
    "	float maximumBlue = texture2DRect(MaximumBlueTex,vec2(0.0,0.0)).r;\n"
    "	maximum = max(max(maximumRed,maximumGreen),maximumBlue);\n"
    "	if(maximum == 0.0){\n"
    "		maximum = 1000000.0;\n"
    "	}\n"
    "// set new point position to the color intensity in [-1.0,1.0] interval\n"
    "// as this is homogeneous coord. clip space\n"
    "    gl_Position.x =(2.0-4.0/257.0)*(TexCoord.x/255.0)-1.0+2.0/257.0;\n"
    "	if(bottom == 1.0){\n"
    "           gl_Position.y = -1.0;\n"
    "	}else{\n"
    "		float y = c.r/maximum;\n"
    "		gl_Position.y = 2.0*y-1.0;\n"
    "	}\n"
    "    gl_Position.z = 0.0;\n"
    "}\n"
;
const char* minimal_vert =
    "#extension GL_ARB_texture_rectangle : enable\n"
    "gl_TexCoord[0]=gl_MultiTexCoord0;"
    "gl_Position = ftransform();"
;
const char *histogramMaximum_frag =
    "#extension GL_ARB_texture_rectangle : enable\n"
    "uniform sampler2DRect Tex;\n"
    "void main()\n"
    "{\n"
    "    vec4 a,b,c,d;\n"
    "	vec2 texCoord = gl_TexCoord[0].st;\n"
    "	texCoord.s = (texCoord.s-0.5) * 4.0 + 0.5;\n"
    "    a = texture2DRect(Tex,texCoord.st);\n"
    "	vec2 texCoord1,texCoord2,texCoord3;\n"
    "	texCoord1 = texCoord.st + vec2(1.0,0.0);\n"
    "	texCoord2 = texCoord.st + vec2(2.0,0.0);\n"
    "	texCoord3 = texCoord.st + vec2(3.0,0.0);\n"
    "	if(texCoord1.s <= 256.0){\n"
    "		b = texture2DRect(Tex,texCoord1);\n"
    "	}else{\n"
    "		b = a;\n"
    "	}\n"
    "	if(texCoord2.s <= 256.0){\n"
    "		c = texture2DRect(Tex,texCoord2);\n"
    "	}else{\n"
    "		c = a;\n"
    "	}\n"
    "	if(texCoord3.s <= 256.0){\n"
    "		d = texture2DRect(Tex,texCoord3);\n"
    "	}else{\n"
    "		d = a;\n"
    "	}\n"
    "    gl_FragColor = vec4(max(max(a.r,b.r),max(c.r,d.r)),0.0,0.0,1.0);\n"
    "}\n"
;

NATRON_NAMESPACE_EXIT
