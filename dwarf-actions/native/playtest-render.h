/* In-process atlas builder for the local manual playtest. No external runtime,
 * fixed character assets, gameplay changes, or SDL import redirection. */
#include <bcrypt.h>
static int supported_game(void){
 static int cached=-1;if(cached>=0)return cached;
#ifdef DA_DF5317
 static const uint8_t expected[32]={0x34,0x36,0xf0,0x55,0x3d,0x6f,0xa1,0x7b,0x25,0x71,0x6f,0x8b,0x1f,0x03,0x4b,0x52,0xe3,0xd9,0xdc,0x30,0xbe,0x7f,0x3d,0xda,0xc6,0x7c,0xd0,0xff,0x73,0x1d,0x7b,0x16};
#else
 static const uint8_t expected[32]={0x20,0x57,0x70,0x91,0x8f,0xd5,0x4c,0x96,0xcb,0xbc,0xf8,0x92,0x23,0xeb,0xd4,0x49,0xe2,0xe1,0x13,0xc7,0xc8,0x73,0xed,0x81,0x17,0x7c,0x45,0x11,0xa3,0x45,0x0d,0xb7};
#endif
 wchar_t path[32768];HANDLE file=INVALID_HANDLE_VALUE;BCRYPT_ALG_HANDLE alg=NULL;BCRYPT_HASH_HANDLE hash=NULL;
 uint8_t *object=NULL,buffer[65536],digest[32];DWORD object_size=0,size=0,read=0;int ok=0;
 if(!GetModuleFileNameW(NULL,path,32768))goto done;
 file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,0,NULL);
 if(file==INVALID_HANDLE_VALUE || BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,NULL,0)<0)goto done;
 if(BCryptGetProperty(alg,BCRYPT_OBJECT_LENGTH,(PUCHAR)&object_size,sizeof(object_size),&size,0)<0 || object_size>1048576)goto done;
 object=malloc(object_size);if(!object || BCryptCreateHash(alg,&hash,object,object_size,NULL,0,0)<0)goto done;
 for(;;){if(!ReadFile(file,buffer,sizeof(buffer),&read,NULL))goto done;if(!read)break;if(BCryptHashData(hash,buffer,read,0)<0)goto done;}
 if(BCryptFinishHash(hash,digest,sizeof(digest),0)>=0)ok=!memcmp(digest,expected,32);
done:
 if(hash)BCryptDestroyHash(hash);if(alg)BCryptCloseAlgorithmProvider(alg,0);free(object);if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);
 cached=ok;return ok;
}
typedef struct {double a,b,c,d,e,f;} Matrix;
static Matrix product(Matrix x,Matrix y){return (Matrix){x.a*y.a+x.c*y.b,x.b*y.a+x.d*y.b,x.a*y.c+x.c*y.d,x.b*y.c+x.d*y.d,x.a*y.e+x.c*y.f+x.e,x.b*y.e+x.d*y.f+x.f};}
static Matrix rotation(double x,double y,double angle){double c=cos(angle),s=sin(angle);return (Matrix){c,s,-s,c,x-c*x+s*y,y-s*x-c*y};}
static double eased(double a,double b,double t){if(t<0)t=0;if(t>1)t=1;return a+(b-a)*t*t*(3-2*t);}
static void angles(double phase,int outer_sign,int mine,double *arm_angle,double *body_angle){
 double ready=0,wind=mine?100:88,hit=mine?14:22,a,b;
 if(phase<.34){a=eased(ready,wind,phase/.34);b=eased(0,6,phase/.34);}
 else if(phase<.5){a=eased(wind,hit,(phase-.34)/.16);b=eased(6,-10,(phase-.34)/.16);}
 else if(phase<.59){a=hit;b=-10;}
 else{a=eased(hit,ready,(phase-.59)/.41);b=eased(-10,0,(phase-.59)/.41);}
 *arm_angle=outer_sign*a*0.017453292519943295;*body_angle=outer_sign*b*0.017453292519943295;
}
static int shoulder_pivot(const Record *part,int ax,int ay,double *x,double *y) {
 for(int top=0;top<31;++top) {
  int sum=0,n=0;
  for(int dx=0;dx<32;++dx) if(part->pixels[(top*32+dx)*4+3]>=128) {sum+=dx;++n;}
  if(!n) continue;
  for(int dx=0;dx<32;++dx) if(part->pixels[((top+1)*32+dx)*4+3]>=128) {sum+=dx;++n;}
  *x=32+(part->tile_x-ax)*32+sum/(double)n+.5;
  *y=32+(part->tile_y-ay)*32+top+1.5;
  return 1;
 }
 return 0;
}
static int is_tool(const char *t){return strstr(t,"CLOTHING_") && (strstr(t,"_LH_")||strstr(t,"_RH_")) && (strstr(t,"PICK")||strstr(t,"AXE"));}
static int selected_tool(const char *token,int left,int mine) {
 return is_tool(token) && (strstr(token,"_LH_")!=NULL)==left && (strstr(token,"PICK")!=NULL)==mine;
}
typedef struct { double x,y,weight; } PixelCenter;
static void add_pixels(PixelCenter *center,const Record *r,int ax,int ay) {
 int ox=32+(r->tile_x-ax)*32,oy=32+(r->tile_y-ay)*32;
 for(int y=0;y<32;++y)for(int x=0;x<32;++x) {
  unsigned alpha=r->pixels[(y*32+x)*4+3];
  center->x+=(ox+x+.5)*alpha;center->y+=(oy+y+.5)*alpha;center->weight+=alpha;
 }
}
static double swing_value(double phase,double rest,double wind,double contact) {
 if(phase<.34)return eased(rest,wind,phase/.34);
 if(phase<.5)return eased(wind,contact,(phase-.34)/.16);
 if(phase<.59)return contact;
 return eased(contact,rest,(phase-.59)/.41);
}
static double shortest_turn(double angle) {
 return remainder(angle,6.28318530717958647692);
}
typedef struct { double x,y; } SwingPoint;
typedef struct {
 SwingPoint shoulder,grip,head;
 double arm_angle,arm_length,tool_angle;
} SwingRig;
typedef struct { double arm_angle,radius,tool_angle; } SwingKey;
/* E, W, S, N, SE, SW, NE, NW in unflipped coordinates. */
static const SwingPoint swing_directions[]={{1,0},{-1,0},{0,1},{0,-1},{1,1},{-1,1},{1,-1},{-1,-1}};
static SwingPoint place(Matrix m,SwingPoint p) {
 return (SwingPoint){m.a*p.x+m.c*p.y+m.e,m.b*p.x+m.d*p.y+m.f};
}
static SwingKey swing_key(const SwingRig *rig,SwingPoint wrist,SwingPoint head) {
 double dx=wrist.x-rig->shoulder.x,dy=wrist.y-rig->shoulder.y;
 double distance=hypot(dx,dy),angle=atan2(dy,dx);
 double radius=fmax(rig->arm_length*.75,fmin(rig->arm_length*1.55,distance));
 wrist=(SwingPoint){rig->shoulder.x+radius*cos(angle),rig->shoulder.y+radius*sin(angle)};
 return (SwingKey){shortest_turn(angle-rig->arm_angle),radius/rig->arm_length,
                   shortest_turn(atan2(head.y-wrist.y,head.x-wrist.x)-rig->tool_angle)};
}
static void targeted_pose(double phase,int bank,int mine,const SwingRig *rig,Matrix *body,Matrix *arm,Matrix *tool) {
 SwingPoint d=swing_directions[bank];
 SwingPoint s=rig->shoulder,g=rig->grip;
 double lean=swing_value(phase,0,-d.x*.025,d.x*(mine?.04:.07));
 SwingKey wind=swing_key(rig,(SwingPoint){48+d.x*6,42+d.y*1.5},(SwingPoint){48+d.x*11,28+d.y*3});
 SwingKey hit=swing_key(rig,(SwingPoint){48+d.x*13,54+d.y*7},(SwingPoint){48+d.x*25,55+d.y*21});
 /* Keep the return on the same arc as the lift and strike. */
 wind.arm_angle=hit.arm_angle+shortest_turn(wind.arm_angle-hit.arm_angle);
 wind.tool_angle=hit.tool_angle+shortest_turn(wind.tool_angle-hit.tool_angle);
 double arm_turn=swing_value(phase,0,wind.arm_angle,hit.arm_angle);
 double tool_turn=swing_value(phase,0,wind.tool_angle,hit.tool_angle);
 double reach=swing_value(phase,1,wind.radius,hit.radius);
 Matrix upper=rotation(s.x,s.y,arm_turn);
 Matrix axial={reach,0,0,reach,s.x*(1-reach),s.y*(1-reach)};
 *body=rotation(48,55,lean);
 *arm=product(*body,product(upper,axial));
 SwingPoint hand=place(*arm,g);
 *tool=rotation(g.x,g.y,tool_turn);
 tool->e+=hand.x-g.x;
 tool->f+=hand.y-g.y;
}
static int verify_strike(const SwingRig *rig,int mine,int bank) {
 SwingPoint direction=swing_directions[bank];
 Matrix body,arm,tool;
 targeted_pose(.34,bank,mine,rig,&body,&arm,&tool);
 SwingPoint raised=place(tool,rig->head);
 targeted_pose(.53,bank,mine,rig,&body,&arm,&tool);
 SwingPoint landed=place(tool,rig->head);
 return (!direction.x || direction.x*(landed.x-48)>2) &&
        (!direction.y || direction.y*(landed.y-52)>2) && landed.y>raised.y+1;
}
static int role_of(const char *t,int left){
 if(!strcmp(t,"SHADOW"))return 0;
 if(strstr(t,"RIGHT_LEG")||strstr(t,"LEFT_LEG")||strstr(t,"RIGHT_FOOT")||strstr(t,"LEFT_FOOT")||strstr(t,"CLOTHING_RL_")||strstr(t,"CLOTHING_LL_")||strstr(t,"CLOTHING_RF_")||strstr(t,"CLOTHING_LF_")||strstr(t,"WAIST"))return 1;
 if(left?(strstr(t,"LEFT_HAND")||strstr(t,"LEFT_SHOULDER")||strstr(t,"CLOTHING_LH_")||strstr(t,"CLOTHING_LA_")):
          (strstr(t,"RIGHT_HAND")||strstr(t,"RIGHT_SHOULDER")||strstr(t,"CLOTHING_RH_")||strstr(t,"CLOTHING_RA_")))return 2;
 if(left?(strstr(t,"RIGHT_HAND")||strstr(t,"RIGHT_SHOULDER")||strstr(t,"CLOTHING_RH_")||strstr(t,"CLOTHING_RA_")):
          (strstr(t,"LEFT_HAND")||strstr(t,"LEFT_SHOULDER")||strstr(t,"CLOTHING_LH_")||strstr(t,"CLOTHING_LA_")))return 3;
 return 4;
}
static void blend_pixel(uint8_t *d,const uint8_t *s){
 unsigned a=s[3];if(!a)return;if(a==255){memcpy(d,s,4);return;}
 unsigned da=d[3],out=a+da*(255-a)/255;
 for(int i=0;i<3;i++)d[i]=out?(uint8_t)((s[i]*a+d[i]*(255-a)*da/255)/out):0;
 d[3]=(uint8_t)out;
}
static int validate_layers(void){
 uint8_t *pixels=calloc(1,32*32*4);Record *actual=calloc(1,sizeof(Record));if(!pixels||!actual){free(pixels);free(actual);return 0;}
 int checked=0,ok=1;
 for(size_t i=0;i<count && ok;i++)if(records[i].event==2){
  Record *r=records+i;int first=1;
  for(size_t j=0;j<i;j++)if(records[j].event==2 && records[j].tile_x==r->tile_x && records[j].tile_y==r->tile_y)first=0;
  if(!first)continue;
  memset(pixels,0,32*32*4);
  for(size_t j=i;j<count;j++)if(records[j].event==2 && records[j].tile_x==r->tile_x && records[j].tile_y==r->tile_y){
   Record *part=records+j;if(part->sw!=32||part->sh!=32||!part->pixels_ok){ok=0;break;}
   for(int p=0;p<1024;p++)blend_pixel(pixels+p*4,part->pixels+p*4);
  }
  Surface surf;memset(actual,0,sizeof(*actual));
  if(!surface((Surface *)r->destination,&surf) || surf.w!=32 || surf.h!=32){ok=0;break;}
  capture_pixels((Surface *)r->destination,&surf,actual);
  if(!actual->pixels_ok || memcmp(pixels,actual->pixels,4096))ok=0;else checked++;
 }
 free(pixels);free(actual);return ok&&checked>0;
}
static void render_part(uint8_t *out,const Record *r,Matrix m,int ax,int ay,int height){
 double det=m.a*m.d-m.b*m.c;double ia=m.d/det,ib=-m.b/det,ic=-m.c/det,id=m.a/det;
 double ie=(m.c*m.f-m.d*m.e)/det,iff=(m.b*m.e-m.a*m.f)/det;
 int ox=32+(r->tile_x-ax)*32,oy=32+(r->tile_y-ay)*32;
 double left=96,right=0,top=height,bottom=0;
 for(int corner=0;corner<4;++corner) {
  double sx=ox+(corner&1?32:0),sy=oy+(corner&2?32:0);
  double x=m.a*sx+m.c*sy+m.e,y=m.b*sx+m.d*sy+m.f;
  left=fmin(left,x);right=fmax(right,x);top=fmin(top,y);bottom=fmax(bottom,y);
 }
 int x0=(int)fmax(0,floor(left)),x1=(int)fmin(96,ceil(right));
 int y0=(int)fmax(0,floor(top)),y1=(int)fmin(height,ceil(bottom));
 for(int y=y0;y<y1;y++)for(int x=x0;x<x1;x++){
  int sx=(int)floor(ia*(x+.5)+ic*(y+.5)+ie)-ox;
  int sy=(int)floor(ib*(x+.5)+id*(y+.5)+iff)-oy;
  if(sx>=0 && sy>=0 && sx<32 && sy<32)blend_pixel(out+((size_t)y*96+x)*4,r->pixels+(sy*32+sx)*4);
 }
}
/* The head is a broad outer patch of the original sprite. The center of the
 * entire sprite can sit on the handle or even behind the gripping hand. */
static int find_tool_head(const uint8_t *mask,SwingPoint grip,SwingPoint *head) {
 double best=0;
 for(int y=0;y<80;++y)for(int x=0;x<96;++x) {
  if(!mask[(y*96+x)*4+3])continue;
  double distance=hypot(x+.5-grip.x,y+.5-grip.y);
  if(distance<4)continue;
  PixelCenter patch={0};
  for(int dy=-3;dy<=3;++dy)for(int dx=-3;dx<=3;++dx) {
   int px=x+dx,py=y+dy;
   if(px<0 || px>=96 || py<0 || py>=80 || dx*dx+dy*dy>10)continue;
   unsigned alpha=mask[(py*96+px)*4+3];
   patch.x+=(px+.5)*alpha;patch.y+=(py+.5)*alpha;patch.weight+=alpha;
  }
  double score=patch.weight*sqrt(distance);
  if(score>best) {
   best=score;
   *head=(SwingPoint){patch.x/patch.weight,patch.y/patch.weight};
  }
 }
 return best>0;
}
static int save_tga(const char *path,const uint8_t *atlas,int height){
 int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,NULL,0);if(n<1||n>32760)return 0;
 wchar_t *wide=malloc((size_t)n*sizeof(wchar_t));if(!wide)return 0;MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,wide,n);
 FILE *file=_wfopen(wide,L"wb");free(wide);if(!file)return 0;
 uint8_t header[18]={0};header[2]=2;header[12]=0;header[13]=9;header[14]=(uint8_t)height;header[15]=(uint8_t)(height>>8);header[16]=32;header[17]=0x28;
 int ok=fwrite(header,1,18,file)==18;
 uint8_t row[2304*4];
 for(int y=0;y<height && ok;y++){
  for(int x=0;x<2304;x++){const uint8_t *p=atlas+((size_t)y*2304+x)*4;uint8_t *q=row+x*4;q[0]=p[2];q[1]=p[1];q[2]=p[0];q[3]=p[3];}
  ok=fwrite(row,1,sizeof(row),file)==sizeof(row);
 }
 if(fclose(file))ok=0;return ok;
}
static int build_swing(lua_State *s,int targeted){
 size_t length=0;const char *path=L.tolstring(s,1,&length);const char *error="No valid captured appearance";
 const char *requested=L.tolstring(s,2,NULL);
 int ok=0,left=0,mine=0,ax=-1,ay=-1,parts=0;
 const Record *shoulder=NULL;
 uint8_t *atlas=NULL,*frame=NULL;
 if(!path||!length||length>32760||strlen(path)!=length||InterlockedCompareExchange(&active,0,0))goto done;
 for(size_t i=0;i<count;i++)if(records[i].event==2){
  Record *r=records+i;parts++;
  if(ax<0 && (strstr(r->token,"RIGHT_FOOT")||strstr(r->token,"LEFT_FOOT"))){ax=r->tile_x;ay=r->tile_y;}
  if(is_tool(r->token)){
   int pick=strstr(r->token,"PICK")!=NULL,hand=strstr(r->token,"_LH_")!=NULL;
   if(requested && strcmp(requested,pick?"mine":"chop"))continue;
   if(ok && (mine!=pick || left!=hand)){ok=0;goto done;}
   mine=pick;left=hand;ok=1;
  }
 }
 if(!ok||ax<0||parts>256){ok=0;goto done;}
 error="Appearance capture did not reproduce the original game sprite";
 if(!validate_layers()){ok=0;goto done;}
 for(size_t i=0;i<count;++i)if(records[i].event==2 &&
  strstr(records[i].token,left?"LEFT_SHOULDER":"RIGHT_SHOULDER")) {shoulder=records+i;break;}
 double shoulder_x,shoulder_y;
 error="Could not locate the equipped arm's original shoulder";
 if(!shoulder || !shoulder_pivot(shoulder,ax,ay,&shoulder_x,&shoulder_y)){ok=0;goto done;}
 Matrix identity={1,0,0,1,0,0};
 SwingRig rig={.shoulder={shoulder_x,shoulder_y}};
 int banks=targeted?8:1,frame_height=targeted?80:64;
 atlas=calloc(2304*frame_height*banks,4);frame=calloc(96*frame_height,4);error="Cannot allocate atlas";
 if(!atlas||!frame){ok=0;goto done;}
 if(targeted) {
  PixelCenter grip={0};
  const char *hand=left?"LEFT_HAND":"RIGHT_HAND";
  for(size_t i=0;i<count;++i)if(records[i].event==2) {
   const Record *r=records+i;
   if(strstr(r->token,hand))add_pixels(&grip,r,ax,ay);
   if(selected_tool(r->token,left,mine))render_part(frame,r,identity,ax,ay,frame_height);
  }
  error="Could not locate the original hand and tool";
  if(!grip.weight){ok=0;goto done;}
  rig.grip=(SwingPoint){grip.x/grip.weight,grip.y/grip.weight};
  if(!find_tool_head(frame,rig.grip,&rig.head)){ok=0;goto done;}
  double dx=rig.grip.x-shoulder_x,dy=rig.grip.y-shoulder_y;
  rig.arm_angle=atan2(dy,dx);rig.arm_length=hypot(dx,dy);
  if(rig.arm_length<1){ok=0;goto done;}
  rig.tool_angle=atan2(rig.head.y-rig.grip.y,rig.head.x-rig.grip.x);
  error="Tool head did not reach every target side";
  for(int bank=0;bank<banks;++bank)if(!verify_strike(&rig,mine,bank)){ok=0;goto done;}
 }
 for(int bank=0;bank<banks;++bank)for(int f=0;f<24;f++){
  memset(frame,0,96*frame_height*4);
  Matrix body,work,tool;
  double phase=f/23.0;
  if(targeted)targeted_pose(phase,bank,mine,&rig,&body,&work,&tool);
  else {
   double arm_angle,lean;
   angles(phase,shoulder_x<48?1:-1,mine,&arm_angle,&lean);
   body=rotation(48,55,lean);
   work=product(body,rotation(shoulder_x,shoulder_y,arm_angle));
   tool=work;
  }
  int show_tool=targeted && f>=5 && f<=19;
  for(size_t i=0;i<count;i++)if(records[i].event==2){
   Record *r=records+i;int role=role_of(r->token,left);
   int held=selected_tool(r->token,left,mine);
   if(held && show_tool)continue;
   Matrix m=role==2?(held?tool:work):role>=3?body:identity;
   render_part(frame,r,m,ax,ay,frame_height);
  }
  if(show_tool)for(size_t i=0;i<count;++i)if(records[i].event==2 && selected_tool(records[i].token,left,mine))
   render_part(frame,records+i,tool,ax,ay,frame_height);
  for(int y=0;y<frame_height;y++)
   memcpy(atlas+((size_t)(bank*frame_height+y)*2304+f*96)*4,frame+(size_t)y*96*4,96*4);
 }
 error="Cannot write generated atlas";ok=save_tga(path,atlas,frame_height*banks);
done:
 free(atlas);free(frame);L.table(s,0,9);boolfield(s,"ok",ok);
 if(ok){intfield(s,"anchor_x",ax);intfield(s,"anchor_y",ay);intfield(s,"parts",parts);intfield(s,"frames",24);strfield(s,"hand",left?"LH":"RH");strfield(s,"kind",mine?"mine":"chop");boolfield(s,"exact_rest_match",1);}
 else strfield(s,"error",error);
 return 1;
}
static int build_playtest(lua_State *s){return build_swing(s,0);}
static int build_targeted_swing(lua_State *s){return build_swing(s,1);}
