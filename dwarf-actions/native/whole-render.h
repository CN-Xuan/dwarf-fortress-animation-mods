/* Rotate already composed native creature tiles; no hooks or cache refresh. */
static int build_whole(lua_State *s){
 size_t n=0;const char *path=L.tolstring(s,1,&n),*description=L.tolstring(s,2,NULL);
 const char *error="Invalid composed-sprite request";int ok=0,ax,ay,direction,offset=0,used=0;
 Record *parts=calloc(6,sizeof(Record));uint8_t *atlas=NULL,*frame=NULL;
 if(!path||!n||strlen(path)!=n||!description||!parts)goto done;
 error="Unsupported game executable";if(!supported_game())goto done;
 if(sscanf(description,"%d %d %d %n",&ax,&ay,&direction,&offset)!=3 || ax<0||ax>2||ay<0||ay>1||(direction!=1&&direction!=-1))goto done;
 HMODULE sdl=GetModuleHandleW(L"SDL2.dll");if(!sdl)goto done;
 get_rgba=(RGBA)GetProcAddress(sdl,"SDL_GetRGBA");
 const char *at=description+offset;error="Native composed tile is unavailable";
 while(*at && used<6){int x,y,read=0;unsigned long long address=0;
  if(sscanf(at,"%d %d %llu %n",&x,&y,&address,&read)!=3||read<1||x<0||x>2||y<0||y>1)goto done;
  at+=read;Record *r=parts+used;Surface surface_data;
  if(!surface((Surface *)(uintptr_t)address,&surface_data)||surface_data.w!=32||surface_data.h!=32)goto done;
  r->sw=32;r->sh=32;r->tile_x=x;r->tile_y=y;capture_pixels((Surface *)(uintptr_t)address,&surface_data,r);
  if(!r->pixels_ok)goto done;used++;
 }
 if(*at||!used)goto done;
 atlas=calloc(2304*64,4);frame=calloc(96*64,4);error="Cannot allocate whole-sprite atlas";
 if(!atlas||!frame)goto done;
 for(int f=0;f<24;f++){
  /* West-facing sprite: positive lean prepares, negative lean strikes. */
  double phase=f/24.0,angle;
  if(phase<.35)angle=eased(0,7,phase/.35);
  else if(phase<.53)angle=eased(7,-9,(phase-.35)/.18);
  else if(phase<.62)angle=-9;
  else angle=eased(-9,0,(phase-.62)/.38);
  Matrix m=rotation(48,63,angle*direction*0.017453292519943295);
  memset(frame,0,96*64*4);
  for(int i=0;i<used;i++)render_part(frame,parts+i,m,ax,ay,64);
  for(int y=0;y<64;y++)memcpy(atlas+((size_t)y*2304+f*96)*4,frame+(size_t)y*96*4,96*4);
 }
 error="Cannot write whole-sprite atlas";ok=save_tga(path,atlas,64);
done:
 free(parts);free(atlas);free(frame);L.table(s,0,3);boolfield(s,"ok",ok);
 if(ok){intfield(s,"frames",24);intfield(s,"tiles",used);}else strfield(s,"error",error);
 return 1;
}
