Performance shop scope and provenance

Origins: **U** = the existing upstream code; **D** = game-file structure and names; **P** = previously recorded original-program findings, with PC addresses below. No new executable inspection was performed.
The original gap is established by U `main.c:shop_build`: only Engine and Transmission were offered; U `shop.h:SHOP_PERF_*` and `shop_price_book_walk` already enumerate/read ten categories.

| Category | Offered effect and limits | Origin |
|---|---|---|
| Weight Reduction | Mass scales toward the car's target; yaw scale blends; existing contact/body readers rebuild inertia. | P `0x5a6b50`; U `stage5_car_read`, `stage5_body_car_read`, `ct_inertia` |
| Transmission | Existing upstream tier/gearbox selection retained; also supplied to the dynamic drivetrain. | U `n2_global_physics_attr`, `phys_vehicle_from_source`; P `0x5a6bd0` establishes the target block layout |
| Nitrous | Omitted: legacy boost is granted, without a purchased bottle/depletion model; dynamic drivetrain has no nitrous input. | U `main.c` nitro handling, `DrvCar`; P `0x5ac55b–0x5ac59f` describes targets, not an upstream tank consumer |
| Engine | Engine target torque scales by package share in both backends, avoiding overlap between the old engine tier arrays and ECU torque. Missing package data retains the upstream fallback. | U `n2_global_physics_attr`, `phys_vehicle_from_source`; P `0x5a6d00` establishes the engine target and share |
| Turbo | Secondary torque blends toward the car's target curve. No pressure model or boost dial is invented. | P `0x5a6e30`; U stock secondary-curve and torque consumers |
| Suspension | Dynamic drivetrain only: progression, stiffness, anti-roll and centre height use the car's targets. Remaining suspension fields retain stock values. | P `0x5a6fa0`; U `stage5_car_read`, `ct_spring`, `stage5_body_car_read` |
| Brakes | Dynamic drivetrain only: service/handbrake strengths blend toward the car's targets; bias remains stock. | P `0x5a7140`; U `stage3_car_read`, `brk_distribute`, `brk_handbrake` |
| ECU | Adds torque and selected RPM increments; components 45/46/51 clear the dynamic drivetrain's governor. | P `0x5a71c0`; U torque, shift-table and resistance consumers |
| Tires | Dynamic drivetrain only: both axles' peak/sliding grip blend toward their targets. | P `0x5a7360`; U `stage1_car_read`, drivetrain grip consumers |
| Aero | Omitted: automatic component/package selection is outside this change, and legacy has no matching downforce consumer. | P `0x5a6880`, `0x5a74a0`, branch `0x5ac5df`; U legacy `PhysVehicle` |

D: package descriptors in GLOBALB chunk `0x34a15` supply component IDs, names, prices and axis shares; U already sums each tier's prices and shows its contents. New categories use those prices without guessed fallbacks. P `0x5a6580` establishes share summation and mean/clamp behavior; selecting all tiers through the bought tier is this project's cumulative-package policy, consistent with observed sums of the D axis shares, not a claim about retail component exclusions.
Unlock groups for the new categories are **inferred from D**, from unlock messages and shop texts; U supplies the existing lock/progress/ownership behavior. Icons are D texture names; weight uses U's already-used generic performance-shop icon.
U supplies the preview measurements: first-gear wheel torque/mass, gearing-limited speed, mean peak grip. Previews now use configured records; brake/suspension changes need not move these particular bars. These are comparison bars, not retail ratings.
Stock records are copied into an in-memory single-car container for the existing U readers. Fits rebuild from stock, preserving source files. U's garage format gains an optional level suffix; old records default the new categories to stock. New-category validation precedes payment; refused purchases preserve installed state, ownership and cash.
Limits: only the fields above are established here; full retail package composition, individual components/exclusions, uniques, discounts, damper/travel/steering upgrades and brake-bias upgrades are not implemented. Drag/drift retain U's legacy backend: chassis upgrades affect ordinary dynamic driving, while weight/torque/RPM feed legacy too. Legacy mass/curve tiers hidden by its thrust cap are not offered. The existing 1024-key career ownership limit remains; a full table refuses purchases without charging. Visual/gameplay acceptance remains with the lead.
