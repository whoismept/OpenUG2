/* shop_cam.h -- the shop's part preview cameras (PROVENANCE SHOP-12).
 *
 * Header-only and GL-free: tools/shop_test.c drives it. The values are the retail preset tables as
 * recorded in Mert's local research notes (STORE_KAMERA_ACILARI_LOKAL, 2 Dec 2026: the part table of
 * 49 normal + 49 SUV presets, the Hummer engine preset, 14 vinyl presets and the two whole-car
 * presets). The fields keep the names of those notes: TurntableRot, FrontWheelRot, FoV, XEye, XLook,
 * YEye, XRot, Zoom, YRot.
 *
 * What the fields mean was measured, not guessed: the camera of an original PC frame (Car Specialties, 640 x 480
 * picture) was solved from 20 points of the room's own geometry (1.7 px rms, tools/ has no copy of the frame). It
 * stands at depth -3.90 and 1.42 m over the floor, looks at about 1.31 m and has a 35.2 degree lens: the whole-car
 * row's Zoom -4, YRot 1.3997, YEye 1.3 and FoV 32 x the main view's 1.1. So, despite their names, the fields are two
 * points in the platform's own space (x to the camera's right, y down the room, z up from its floor):
 *   XRot, Zoom, YRot    where the eye stands  (x, y, z)
 *   XEye, XLook, YEye   the point it looks at (x, y, z)
 *   FoV                 horizontal lens (deg), through the main view's projection
 *   TurntableRot        the car's turn on the turntable (deg): 270 shows its front, 90 its rear, 0 its right side,
 *                       180 its left (the door and quarter decal presets name their side)
 *   FrontWheelRot       the front wheels' steer (deg, + to the left)
 * The turntable (DISC01) stands at (0, 5.4), its top 0.16 over the floor, so the eye is 9.4 m from the car.
 */
#ifndef OPENUG2_SHOP_CAM_H
#define OPENUG2_SHOP_CAM_H
#include <math.h>
#include <string.h>

typedef struct { float turn, wheel, fov, xeye, xlook, yeye, xrot, zoom, yrot; } ShopCamPreset;

/* rows of each car group, in table order */
enum {
    SCAM_FRONT_BRAKE, SCAM_FRONT_BUMPER, SCAM_REAR_BUMPER, SCAM_SKIRT, SCAM_SPOILER, SCAM_WIDE_BODY,
    SCAM_HOOD, SCAM_ROOF, SCAM_FRONT_WHEEL, SCAM_ENGINE, SCAM_EXHAUST, SCAM_TRUNK_AUDIO, SCAM_NEON,
    SCAM_NEON_ENGINE, SCAM_NEON_CABIN, SCAM_NEON_TRUNK, SCAM_WINDOW_TINT, SCAM_HEADLIGHT, SCAM_BRAKELIGHT,
    SCAM_DECAL_FRONT_WINDOW, SCAM_DECAL_REAR_WINDOW, SCAM_DECAL_LEFT_DOOR, SCAM_DECAL_RIGHT_DOOR,
    SCAM_DECAL_LEFT_QUARTER, SCAM_DECAL_RIGHT_QUARTER, SCAM_DECAL_HOOD, SCAM_BASE_PAINT, SCAM_PAINT_SPOILER,
    SCAM_PAINT_RIM, SCAM_PAINT_EXHAUST, SCAM_PAINT_ENGINE, SCAM_PAINT_BRAKE, SCAM_VINYL_LAYER0,
    SCAM_KIT_CARBON, SCAM_HOOD_CARBON, SCAM_DOOR_CARBON, SCAM_TRUNK_CARBON, SCAM_HEADLIGHT_BULB,
    SCAM_DOOR_STYLE, SCAM_HYDRAULICS, SCAM_NOS_PURGE, SCAM_WING_MIRROR,
    SCAM_ANIMATE1, SCAM_ANIMATE7 = SCAM_ANIMATE1 + 6, SCAM_ROWS,
    SCAM_STATIC = -1   /* the whole car: the "sedans" / "suvs" preset */
};
/* the vinyl rows of each group: hoods, manufacturer, body, unique, toplayer, artfactory, contest */
enum { SCAM_VINYL_HOODS, SCAM_VINYL_MANUFACTURER, SCAM_VINYL_BODY, SCAM_VINYL_UNIQUE, SCAM_VINYL_TOPLAYER,
       SCAM_VINYL_ARTFACTORY, SCAM_VINYL_CONTEST, SCAM_VINYL_ROWS };

static const ShopCamPreset shop_cam_part[2][SCAM_ROWS] = { {
    { 322.760406f, 26.0f, 15.0f, 0.599699974f, 4.48159981f, 0.599399984f, -0.0601999983f, -4.0f, 1.29900002f },   /* Front Brake */
    { 249.738998f, 21.6723003f, 24.0f, -0.336199999f, 4.48159981f, 0.970000029f, -0.0601999983f, -4.0f, 1.2033f },   /* Front Bumper */
    { 73.9326019f, 21.6723003f, 25.0f, -0.3671f, 4.48159981f, 1.09860003f, -0.0601999983f, -4.0f, 1.23000002f },   /* Rear Bumper */
    { 315.0f, 23.6221008f, 23.6221008f, -0.25f, 4.80600023f, 0.999300003f, -0.134399995f, -4.0f, 1.66949999f },   /* Skirt */
    { 121.6744f, 21.6723003f, 30.0f, 0.199499995f, 4.48159981f, 1.19990003f, 0.0f, -4.0f, 1.60520005f },   /* Spoiler */
    { 296.565186f, 21.6723003f, 32.0f, 0.100000001f, 4.60720015f, 1.07980001f, -0.0601999983f, -4.0f, 2.4059f },   /* Wide Body */
    { 244.553696f, 21.6723003f, 34.0f, -0.334199995f, 4.60720015f, 1.11979997f, -0.134399995f, -4.0f, 2.80539989f },   /* Hood */
    { 299.969604f, 21.6723003f, 20.0f, -0.134299994f, 4.07350016f, 1.62950003f, -0.100000001f, -4.0f, 3.62409997f },   /* Roof */
    { 31.2175007f, -24.0f, 26.0f, 0.165399998f, 4.60720015f, 1.13999999f, 0.0f, -4.0f, 1.09920001f },   /* Front Wheel */
    { 254.810699f, 22.0f, 21.0f, -0.196199998f, 4.16099977f, 1.22169995f, 0.0f, -4.0f, 3.09949994f },   /* Engine */
    { 97.254097f, 16.0f, 26.0f, 0.0f, 4.60720015f, 1.04980004f, 0.0f, -4.0f, 1.29920006f },   /* Exhaust */
    { 90.0f, 1.0f, 20.0f, 0.0f, 4.48159981f, 0.898599982f, -0.0601999983f, -2.0f, 3.9993f },   /* Audio */
    { 295.151093f, 16.0f, 30.0f, 0.075000003f, 4.49100018f, 1.0589f, 0.0f, -4.0f, 1.20000005f },   /* Neon */
    { 254.810699f, 22.0f, 21.0f, -0.196199998f, 4.16099977f, 1.22169995f, 0.0f, -4.0f, 3.09949994f },   /* Neon Engine */
    { 295.151093f, 16.0f, 30.0f, 0.0f, 4.49100018f, 0.958999991f, 0.0f, -4.0f, 1.20000005f },   /* Neon Cabin */
    { 74.7914963f, -16.0f, 20.0f, -0.400000006f, 4.49100018f, 0.958500028f, 0.0f, -4.0f, 4.19910002f },   /* Neon Trunk */
    { 55.4159012f, 16.0f, 32.0f, -0.209999993f, 4.27699995f, 1.1451f, 0.0f, -4.0f, 2.39969993f },   /* Window Tint */
    { 262.946289f, -15.0f, 25.0f, -0.0960000008f, 4.16099977f, 0.949899971f, 0.0f, -4.0f, 1.20000005f },   /* Headlight */
    { 104.0f, 21.6723003f, 26.5f, 0.25f, 4.44999981f, 1.0596f, 0.0f, -4.0f, 1.29980004f },   /* Brakelight */
    { 264.263885f, 16.0f, 14.0f, 0.0f, 4.0f, 1.49450004f, 0.0f, -4.0f, 2.79900002f },   /* Front Window Decal */
    { 83.5174026f, -16.0f, 14.0f, -0.0299999993f, 4.73099995f, 1.29980004f, 0.0f, -4.0f, 3.19939995f },   /* Rear Window Decal */
    { 149.382401f, -16.0f, 16.0f, -0.66930002f, 4.09200001f, 0.889999986f, 0.0f, -4.0f, 1.20000005f },   /* Left Door Decal */
    { 325.343811f, 16.0f, 16.0f, -0.469799995f, 4.09200001f, 0.889999986f, 0.0f, -4.0f, 1.20000005f },   /* Right Door Decal */
    { 209.617599f, 10.0f, 15.0f, 1.33029997f, 4.64599991f, 1.10000002f, 0.0999599993f, -4.0f, 1.20000005f },   /* Left Quarter Decal */
    { 321.627686f, 10.0f, 15.0f, -1.10020006f, 4.64599991f, 1.10000002f, 0.0999599993f, -4.0f, 1.20000005f },   /* Right Quarter Decal */
    { 259.852386f, -20.0f, 20.0f, -0.100000001f, 4.18400002f, 1.09959996f, 0.0f, -4.0f, 4.69869995f },   /* Hood Decal */
    { 310.812103f, 16.0f, 32.0f, 0.200000003f, 4.48159981f, 1.04990005f, 0.200000003f, -4.0f, 3.00259995f },   /* Base Paint */
    { 121.6744f, 21.6723003f, 30.0f, 0.199499995f, 4.48159981f, 1.19990003f, 0.0f, -4.0f, 1.60520005f },   /* Spoiler Paint */
    { 31.2175007f, -24.0f, 26.0f, 0.165399998f, 4.60720015f, 1.03989995f, 0.0f, -4.0f, 1.29920006f },   /* Rim Paint */
    { 97.254097f, 24.0f, 26.0f, 0.199900001f, 4.60720015f, 0.949899971f, 0.0f, -4.0f, 1.29920006f },   /* Exhaust Paint */
    { 254.810699f, 22.0f, 21.0f, -0.196199998f, 4.16099977f, 1.02199996f, 0.0f, -4.0f, 3.09949994f },   /* Engine Paint */
    { 322.760406f, 26.0f, 15.0f, 0.599699974f, 4.48159981f, 0.599399984f, -0.0601999983f, -4.0f, 1.29900002f },   /* Brake Paint */
    { 0.0f, 16.0f, 35.0f, -0.0700000003f, 4.0f, 1.20000005f, 0.0f, -4.0f, 1.20000005f },   /* Vinyl Layer0 */
    { 239.333496f, -24.0f, 35.0f, -0.100100003f, 4.0f, 1.10000002f, 0.0f, -4.0f, 1.39991999f },   /* Kit Carbon Fibre */
    { 244.553696f, 21.6723003f, 34.0f, -0.334199995f, 4.60720015f, 1.11979997f, -0.134399995f, -4.0f, 2.80539989f },   /* Hood Carbon Fibre */
    { 0.0f, 16.0f, 37.0f, -0.100100003f, 4.0f, 1.0f, 0.0f, -4.0f, 1.20000005f },   /* Door Carbon Fibre */
    { 90.0f, 1.0f, 20.0f, 0.0f, 4.48159981f, 0.898599982f, -0.0601999983f, -4.0f, 6.02860022f },   /* Trunk Carbon Fibre */
    { 262.946289f, -15.0f, 25.0f, -0.0960000008f, 4.16099977f, 0.949899971f, 0.0f, -4.0f, 1.20000005f },   /* Headlight Bulb */
    { 247.978104f, 20.0f, 32.0f, 0.0298999995f, 4.0f, 1.29980004f, 0.0f, -4.0f, 1.20000005f },   /* Door Style */
    { 305.772888f, 0.0f, 32.0f, 0.0298999995f, 4.0f, 1.19972003f, 0.0f, -4.0f, 1.39970005f },   /* Hydraulics */
    { 295.427185f, 20.0f, 30.0f, 0.0997600034f, 4.0f, 1.19992006f, 0.0f, -4.0f, 1.20000005f },   /* Nos Purge */
    { 254.626099f, -25.0f, 20.0f, -0.200800002f, 4.0f, 1.25999999f, 0.0f, -4.0f, 2.09980011f },   /* Side Mirror */
    { 125.288498f, 24.0f, 30.0f, 0.199760005f, 4.0f, 1.35959995f, -0.300099999f, -4.0f, 1.23000002f },   /* Animate Camera1 */
    { 115.843597f, 33.0f, 20.0f, 0.0990400016f, 4.0f, 1.15849996f, -0.201000005f, -4.0f, 1.32159996f },   /* Animate Camera2 */
    { 63.8488007f, -20.0f, 30.0f, -0.00039999999f, 4.0f, 1.39960003f, 0.0f, -4.0f, 3.16880012f },   /* Animate Camera3 */
    { 248.891495f, -28.0f, 17.0f, -0.300399989f, 4.0f, 0.998880029f, -0.400700003f, -4.0f, 1.26999998f },   /* Animate Camera4 */
    { 359.0f, 25.0f, 33.0f, -0.100100003f, 4.0f, 1.83835995f, -0.200299993f, -4.0f, 3.59809995f },   /* Animate Camera5 */
    { 233.100906f, -35.0f, 20.0f, -0.100400001f, 4.0f, 0.998880029f, 0.199320003f, -4.0f, 1.26999998f },   /* Animate Camera6 */
    { 307.0f, 20.0f, 30.0f, 0.0999599993f, 4.0f, 1.20000005f, 0.0f, -4.0f, 1.26999998f },   /* Animate Camera7 */
}, {
    { 322.760406f, 26.0f, 15.0f, 0.599699974f, 4.48159981f, 0.599399984f, -0.0601999983f, -4.0f, 1.29900002f },   /* Front Brake */
    { 249.738998f, 21.6723003f, 30.0f, -0.336199999f, 4.48159981f, 1.26979995f, -0.0601999983f, -4.0f, 1.2033f },   /* Front Bumper */
    { 73.9326019f, 21.6723003f, 34.0f, -0.3671f, 4.48159981f, 1.39849997f, -0.0601999983f, -4.0f, 1.23000002f },   /* Rear Bumper */
    { 315.0f, 23.6221008f, 27.0f, -0.25f, 4.80600023f, 1.04999995f, -0.134399995f, -4.0f, 1.66949999f },   /* Skirt */
    { 121.6744f, 24.6723003f, 38.0f, 0.399100006f, 4.48159981f, 1.59959996f, 0.0f, -4.0f, 1.60520005f },   /* Spoiler */
    { 296.565186f, 21.6723003f, 37.0f, 0.100000001f, 4.60720015f, 1.37960005f, -0.0601999983f, -4.0f, 2.4059f },   /* Wide Body */
    { 244.553696f, 21.6723003f, 38.0f, -0.334199995f, 4.60720015f, 1.41970003f, -0.134399995f, -4.0f, 2.80539989f },   /* Hood */
    { 299.969604f, 21.6723003f, 23.0f, -0.134299994f, 4.07350016f, 2.02920008f, -0.100000001f, -4.0f, 3.62409997f },   /* Roof */
    { 31.2175007f, -24.0f, 33.0f, -0.0346999988f, 4.60720015f, 1.3398f, 0.0f, -4.0f, 1.09920001f },   /* Front Wheel */
    { 254.810699f, -22.0f, 25.0f, -0.296200007f, 4.16099977f, 1.22169995f, 0.0f, -4.0f, 3.69919991f },   /* Engine */
    { 97.254097f, 16.0f, 34.0f, 0.0f, 4.60720015f, 1.4497f, 0.0f, -4.0f, 1.29920006f },   /* Exhaust */
    { 90.0f, 1.0f, 25.0f, 0.0f, 4.48159981f, 1.1983f, -0.0601999983f, -4.0f, 2.02740002f },   /* Audio */
    { 295.151093f, 25.0f, 35.0f, 0.075000003f, 4.49100018f, 1.25883996f, 0.0f, -4.0f, 1.20000005f },   /* Neon */
    { 254.810699f, -22.0f, 25.0f, -0.296200007f, 4.16099977f, 1.22169995f, 0.0f, -4.0f, 3.69919991f },   /* Neon Engine */
    { 295.151093f, 16.0f, 30.0f, 0.0f, 4.49100018f, 0.958999991f, 0.0f, -4.0f, 1.20000005f },   /* Neon Cabin */
    { 74.7914963f, -16.0f, 26.0f, -0.400299996f, 4.49100018f, 1.25829995f, 0.0f, -4.0f, 2.29839993f },   /* Neon Trunk */
    { 55.4159012f, 16.0f, 38.0f, -0.209999993f, 4.27699995f, 1.44500005f, 0.0f, -4.0f, 2.39969993f },   /* Window Tint */
    { 262.946289f, 24.0f, 31.0f, -0.0960000008f, 4.16099977f, 1.34979999f, 0.0f, -4.0f, 1.20000005f },   /* Headlight */
    { 104.0f, 24.6723003f, 34.0f, 0.25f, 4.44999981f, 1.45940006f, 0.0f, -4.0f, 1.29980004f },   /* Brakelight */
    { 264.263885f, 16.0f, 19.0f, -0.100000001f, 4.0f, 1.69439995f, 0.0f, -4.0f, 2.79900002f },   /* Front Window Decal */
    { 83.5174026f, -16.0f, 20.0f, -0.230000004f, 4.73099995f, 1.39979994f, 0.0f, -4.0f, 3.19939995f },   /* Rear Window Decal */
    { 149.382401f, -24.0f, 17.0f, -0.66930002f, 4.09200001f, 1.08995998f, 0.0f, -4.0f, 1.20000005f },   /* Left Door Decal */
    { 325.343811f, 24.0f, 16.0f, 0.0300399996f, 4.09200001f, 1.08987999f, 0.0f, -4.0f, 1.20000005f },   /* Right Door Decal */
    { 209.617599f, 10.0f, 15.0f, 1.33029997f, 4.64599991f, 1.10000002f, 0.0999599993f, -4.0f, 1.20000005f },   /* Left Quarter Decal */
    { 321.627686f, 10.0f, 15.0f, -1.20027995f, 4.64599991f, 1.10000002f, 0.0999599993f, -4.0f, 1.20000005f },   /* Right Quarter Decal */
    { 259.852386f, -20.0f, 22.0f, -0.100000001f, 4.18400002f, 1.09959996f, 0.0f, -4.0f, 5.39849997f },   /* Hood Decal */
    { 310.812103f, 24.0f, 39.0f, 0.200000003f, 4.48159981f, 1.34979999f, 0.200000003f, -4.0f, 3.00259995f },   /* Base Paint */
    { 121.6744f, 24.6723003f, 38.0f, 0.399100006f, 4.48159981f, 1.49951994f, 0.0f, -4.0f, 1.60520005f },   /* Spoiler Paint */
    { 31.2175007f, -24.0f, 33.0f, -0.0346999988f, 4.60720015f, 1.3398f, 0.0f, -4.0f, 1.09920001f },   /* Rim Paint */
    { 97.254097f, 16.0f, 35.0f, 0.0f, 4.60720015f, 1.39999998f, 0.0f, -4.0f, 1.29920006f },   /* Exhaust Paint */
    { 254.810699f, -22.0f, 25.0f, -0.296200007f, 4.16099977f, 1.22169995f, 0.0f, -4.0f, 3.69919991f },   /* Engine Paint */
    { 322.760406f, 26.0f, 15.0f, 0.599699974f, 4.48159981f, 0.599399984f, -0.0601999983f, -4.0f, 1.29900002f },   /* Brake Paint */
    { 0.0f, 25.0f, 40.0f, -0.170100003f, 4.0f, 1.20000005f, 0.0f, -4.0f, 1.20000005f },   /* Vinyl Layer0 */
    { 239.333496f, -24.0f, 35.0f, -0.100100003f, 4.0f, 1.10000002f, 0.0f, -4.0f, 1.39991999f },   /* Kit Carbon Fibre */
    { 244.553696f, 21.6723003f, 38.0f, -0.334199995f, 4.60720015f, 1.41970003f, -0.134399995f, -4.0f, 2.80539989f },   /* Hood Carbon Fibre */
    { 0.0f, 16.0f, 37.0f, -0.100100003f, 4.0f, 1.0f, 0.0f, -4.0f, 1.20000005f },   /* Door Carbon Fibre */
    { 74.7914963f, -16.0f, 26.0f, -0.400299996f, 4.49100018f, 1.25829995f, 0.0f, -4.0f, 2.29839993f },   /* Trunk Carbon Fibre */
    { 262.946289f, 24.0f, 31.0f, -0.0960000008f, 4.16099977f, 1.34979999f, 0.0f, -4.0f, 1.20000005f },   /* Headlight Bulb */
    { 247.978104f, -20.0f, 34.0f, 0.0298999995f, 4.0f, 1.29980004f, 0.0f, -4.0f, 1.20000005f },   /* Door Style */
    { 305.772888f, 0.0f, 37.0f, 0.0298999995f, 4.0f, 1.49960005f, 0.0f, -4.0f, 1.39970005f },   /* Hydraulics */
    { 295.427185f, 20.0f, 33.0f, 0.0997600034f, 4.0f, 1.29991996f, 0.0f, -4.0f, 1.20000005f },   /* Nos Purge */
    { 254.626099f, -25.0f, 25.0f, -0.300799996f, 4.0f, 1.25999999f, 0.0f, -4.0f, 2.09980011f },   /* Side Mirror */
    { 125.288498f, 26.0f, 35.0f, 0.199760005f, 4.0f, 1.6595f, -0.300099999f, -4.0f, 1.26999998f },   /* Animate Camera1 */
    { 66.5241394f, -33.0f, 25.0f, -0.301160008f, 4.0f, 1.45819998f, -0.201000005f, -4.0f, 1.31991994f },   /* Animate Camera2 */
    { 63.8488007f, -30.0f, 35.0f, -0.00039999999f, 4.0f, 1.69939995f, 0.0f, -4.0f, 3.16880012f },   /* Animate Camera3 */
    { 248.891495f, -30.0f, 23.0f, -0.300399989f, 4.0f, 1.29884005f, -0.400700003f, -4.0f, 1.26999998f },   /* Animate Camera4 */
    { 359.0f, 33.0f, 35.0f, -0.100100003f, 4.0f, 1.83835995f, -0.200299993f, -4.0f, 3.59809995f },   /* Animate Camera5 */
    { 233.100906f, -35.0f, 25.0f, -0.100400001f, 4.0f, 1.39883995f, 0.199320003f, -4.0f, 1.29727995f },   /* Animate Camera6 */
    { 307.0f, 20.0f, 36.0f, 0.0999599993f, 4.0f, 1.59990001f, 0.0f, -4.0f, 1.26999998f },   /* Animate Camera7 */
} };
static const ShopCamPreset shop_cam_static[2] = {
     { 305.772888f, 30.0f, 32.0f, 0.0f, 4.0f, 1.29999995f, 0.0f, -4.0f, 1.39970005f },   /* sedans */
     { 305.772888f, 26.0f, 37.0f, 0.0f, 4.0f, 1.49960005f, 0.0f, -4.0f, 1.39970005f },   /* suvs */
};
static const ShopCamPreset shop_cam_hummer_engine =
{ 199.572098f, -22.0f, 15.0f, -1.3348f, 4.60720015f, 1.54999995f, -0.134399995f, -4.0f, 5.0f };
static const ShopCamPreset shop_cam_vinyl[2][SCAM_VINYL_ROWS] = { {
    { 254.810699f, 22.0f, 21.0f, -0.196199998f, 4.16099977f, 1.09920001f, 0.0f, -4.0f, 5.49730015f },   /* vinyl hoods */
    { 317.70929f, 24.0f, 32.0f, 0.0f, 4.46070004f, 1.17980003f, -0.0601999983f, -4.0f, 2.4059f },   /* vinyl manufacturer */
    { 222.511093f, 24.0f, 32.0f, -0.167099997f, 4.46070004f, 1.17980003f, -0.0601999983f, -4.0f, 2.4059f },   /* vinyl body */
    { 317.70929f, 24.0f, 32.0f, 0.0f, 4.46070004f, 1.17980003f, -0.0601999983f, -4.0f, 2.4059f },   /* vinyl unique */
    { 0.0f, 16.0f, 35.0f, -0.0700000003f, 4.0f, 1.20000005f, 0.0f, -4.0f, 1.20000005f },   /* vinyl toplayer */
    { 317.70929f, 24.0f, 32.0f, 0.0f, 4.46070004f, 1.17980003f, -0.0601999983f, -4.0f, 2.4059f },   /* vinyl artfactory */
    { 317.70929f, 24.0f, 32.0f, 0.0f, 4.46070004f, 1.17980003f, -0.0601999983f, -4.0f, 2.4059f },   /* vinyl contest */
}, {
    { 254.810699f, 22.0f, 28.0f, -0.296200007f, 4.16099977f, 1.42159998f, 0.0f, -4.0f, 4.69890022f },   /* vinyl hoods */
    { 317.70929f, 28.0f, 36.0f, 0.0998999998f, 4.46070004f, 1.37969995f, -0.0601999983f, -4.0f, 2.4059f },   /* vinyl manufacturer */
    { 222.511093f, 28.0f, 38.0f, -0.167099997f, 4.46070004f, 1.47969997f, -0.0601999983f, -4.0f, 2.4059f },   /* vinyl body */
    { 317.70929f, 28.0f, 36.0f, 0.0998999998f, 4.46070004f, 1.37969995f, -0.0601999983f, -4.0f, 2.4059f },   /* vinyl unique */
    { 0.0f, 25.0f, 40.0f, -0.170100003f, 4.0f, 1.20000005f, 0.0f, -4.0f, 1.20000005f },   /* vinyl toplayer */
    { 317.70929f, 28.0f, 36.0f, 0.0998999998f, 4.46070004f, 1.37969995f, -0.0601999983f, -4.0f, 2.4059f },   /* vinyl artfactory */
    { 317.70929f, 28.0f, 36.0f, 0.0998999998f, 4.46070004f, 1.37969995f, -0.0601999983f, -4.0f, 2.4059f },   /* vinyl contest */
} };

/* The retail SUVs (their own preset group); the Hummer also has its own engine view. */
static int shop_cam_is_suv(const char *car) {
    static const char *const suv[] = { "ESCALADE", "HUMMER", "NAVIGATOR" };
    for (int i = 0; car && i < 3; i++) {
        size_t n = strlen(suv[i]), k = 0;
        for (; k < n && car[k] && (car[k] & ~0x20) == suv[i][k]; k++) {}
        if (k == n && !car[k]) return 1;
    }
    return 0;
}
static const ShopCamPreset *shop_cam_preset(int row, const char *car) {
    int suv = shop_cam_is_suv(car);
    if ((row == SCAM_ENGINE || row == SCAM_NEON_ENGINE || row == SCAM_PAINT_ENGINE) && suv && (car[0] & ~0x20) == 'H')
        return &shop_cam_hummer_engine;
    if (row < 0 || row >= SCAM_ROWS) return &shop_cam_static[suv];
    return &shop_cam_part[suv][row];
}

/* Moves `cur` toward `to` by k (0..1); the turn goes the short way round. */
static void shop_cam_ease(ShopCamPreset *cur, const ShopCamPreset *to, float k) {
    float d = fmodf(to->turn - cur->turn + 540.0f, 360.0f) - 180.0f;
#define SCAM_EASE(f) cur->f += (to->f - cur->f) * k
    SCAM_EASE(wheel); SCAM_EASE(fov); SCAM_EASE(xeye); SCAM_EASE(xlook);
    SCAM_EASE(yeye); SCAM_EASE(xrot); SCAM_EASE(zoom); SCAM_EASE(yrot);
#undef SCAM_EASE
    cur->turn = fmodf(cur->turn + d * k + 360.0f, 360.0f);
}

#define SHOP_TURNTABLE_Y 5.4f     /* DISC01's centre in the platform's space */
#define SHOP_TURNTABLE_TOP 0.16f  /* its top over the floor */
/* The view of a preset on a car standing at `base` (its ground point, on the turntable) facing `head` (rad, z up):
 * eye and aim, and the heading of the room's +y along the ground (rad), which the turn sets against the car. */
static void shop_cam_pose(const ShopCamPreset *p, const float base[3], float head, float eye[3], float aim[3], float *view) {
    float t = p->turn * 0.017453293f;
    float fx = cosf(head), fy = sinf(head), lx = -fy, ly = fx;       /* car forward and left */
    float ux = sinf(t) * fx + cosf(t) * lx, uy = sinf(t) * fy + cosf(t) * ly;   /* down the room */
    float rx = uy, ry = -ux;                                         /* to its right */
    float floor = base[2] - SHOP_TURNTABLE_TOP;
    float ey = p->zoom - SHOP_TURNTABLE_Y, ay = p->xlook - SHOP_TURNTABLE_Y;
    eye[0] = base[0] + rx * p->xrot + ux * ey; eye[1] = base[1] + ry * p->xrot + uy * ey; eye[2] = floor + p->yrot;
    aim[0] = base[0] + rx * p->xeye + ux * ay; aim[1] = base[1] + ry * p->xeye + uy * ay; aim[2] = floor + p->yeye;
    if (view) *view = atan2f(uy, ux);
}
#endif

