/* Adapter for upstream shop discovery and the host's current race offers. */
#ifndef OPENUG2_FE_WORLDMAP_CITY_H
#define OPENUG2_FE_WORLDMAP_CITY_H
#include "fe_worldmap.h"
#include "shop.h"
int fwm_city_icons(FeMapIcon *,int,const ShopSite *,int,const ShopProgress *,
                   const ShopCareer *,const int *,const float (*)[3],int);
/* The map spans the city; the HUD's fallback list covers the current region only. */
int fwm_city_snapshot(const char *,const char *const *,int,FeMapIcon *,int,
                      const ShopSite *,int,const ShopProgress *,const ShopCareer *,
                      const int *,const float (*)[3],int);
#endif
