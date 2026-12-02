#pragma once

// Line icons for the ten extremes, as small SVG documents (36x36 viewBox).
// Drawn in white; the editor recolours them (light or amber) when it loads them.

namespace fiverb::icons
{

#define FIVERB_SVG_OPEN  R"(<svg xmlns="http://www.w3.org/2000/svg" width="36" height="36" viewBox="0 0 36 36" fill="none" stroke="#FFFFFF" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">)"
#define FIVERB_SVG_CLOSE "</svg>"

// SPACE
inline const char* closet = FIVERB_SVG_OPEN
    R"(<rect x="12" y="11" width="12" height="18" rx="1"/>)"
    R"(<circle cx="21" cy="20.5" r="0.9" fill="#FFFFFF"/>)"
    R"(<path d="M8 29 H28"/>)" FIVERB_SVG_CLOSE;

inline const char* cathedral = FIVERB_SVG_OPEN
    R"(<path d="M7 31 V15 L18 3 L29 15 V31 Z"/>)"
    R"(<path d="M14 31 V21 Q18 14 22 21 V31"/>)"
    R"(<path d="M18 9 V12"/>)"
    R"(<path d="M4 31 H32"/>)" FIVERB_SVG_CLOSE;

// SURFACE
inline const char* velvet = FIVERB_SVG_OPEN
    R"(<path d="M5 5 H31"/>)"
    R"(<path d="M8 5 C11 13 6 21 9 31"/>)"
    R"(<path d="M14 5 C17 13 12 21 15 31"/>)"
    R"(<path d="M20 5 C23 13 18 21 21 31"/>)"
    R"(<path d="M26 5 C29 13 24 21 27 31"/>)" FIVERB_SVG_CLOSE;

inline const char* glass = FIVERB_SVG_OPEN
    R"(<rect x="6" y="5" width="24" height="26" rx="1.5"/>)"
    R"(<path d="M11 16 L17 10"/>)"
    R"(<path d="M11 21 L21 11"/>)"
    R"(<path d="M22 27 L25 24"/>)" FIVERB_SVG_CLOSE;

// DISTANCE
inline const char* nearIcon = FIVERB_SVG_OPEN
    R"(<circle cx="11" cy="18" r="5" fill="#FFFFFF"/>)"
    R"(<path d="M20 12 Q24 18 20 24"/>)"
    R"(<path d="M25 8 Q31 18 25 28"/>)" FIVERB_SVG_CLOSE;

inline const char* farIcon = FIVERB_SVG_OPEN
    R"(<path d="M4 31 L16.5 12"/>)"
    R"(<path d="M32 31 L19.5 12"/>)"
    R"(<path d="M18 31 V28 M18 24 V21.5 M18 18.5 V17"/>)"
    R"(<path d="M6 12 H30"/>)"
    R"(<circle cx="18" cy="7.5" r="1.8" fill="#FFFFFF"/>)" FIVERB_SVG_CLOSE;

// TEXTURE
inline const char* mist = FIVERB_SVG_OPEN
    R"(<path d="M4 11 C9 8 13 14 18 11 S27 8 32 11"/>)"
    R"(<path d="M7 18 C12 15 16 21 21 18 S29 15 32 17"/>)"
    R"(<path d="M4 25 C9 22 13 28 18 25 S27 22 32 25"/>)" FIVERB_SVG_CLOSE;

inline const char* gravel = FIVERB_SVG_OPEN
    R"(<path d="M5 27 L8 22 L14 21 L16 26 L12 30 L6 30 Z"/>)"
    R"(<path d="M20 24 L24 20 L29 22 L30 28 L24 30 Z"/>)"
    R"(<path d="M13 13 L17 10 L21 13 L19 17 L14 17 Z"/>)"
    R"(<circle cx="26" cy="12" r="1.3" fill="#FFFFFF"/>)"
    R"(<circle cx="8" cy="14" r="1.1" fill="#FFFFFF"/>)"
    R"(<circle cx="22" cy="6" r="1" fill="#FFFFFF"/>)" FIVERB_SVG_CLOSE;

// MOTION
inline const char* frozen = FIVERB_SVG_OPEN
    R"(<path d="M18 4 V32"/>)"
    R"(<path d="M5.9 11 L30.1 25"/>)"
    R"(<path d="M5.9 25 L30.1 11"/>)"
    R"(<path d="M14.5 6.5 L18 9.5 L21.5 6.5"/>)"
    R"(<path d="M14.5 29.5 L18 26.5 L21.5 29.5"/>)" FIVERB_SVG_CLOSE;

inline const char* breathing = FIVERB_SVG_OPEN
    R"(<path d="M3 18 C7 9 11 9 14 18 S21 27 24 18 S30 10 33 15"/>)"
    R"(<path d="M3 25 C7 20 11 20 14 25 S21 30 24 25"/>)" FIVERB_SVG_CLOSE;

#undef FIVERB_SVG_OPEN
#undef FIVERB_SVG_CLOSE

} // namespace fiverb::icons
