#include "font.h"
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32;
#define R16(a) (*(volatile u16*)(a))
#define VRAM ((volatile u16*)0x06000000)
#define SAVE ((volatile u8*)0x0E000000)
#ifndef EEPROM
__attribute__((used)) static const char save_type[] = "FLASH1M_V103";
#endif
static void text(int x,int y,const char*s,u16 color){for(;*s;s++,x+=6)for(int r=0;r<11;r++)for(int c=0;c<6;c++)VRAM[(y+r)*240+x+c]=font[*s-32][r]>>c&1?color:0;}
static void num(char*o,u32 v,int n){while(n--){o[n]='0'+v%10;v/=10;}}
static void wait(void){while(R16(0x04000006)>=160);while(R16(0x04000006)<160);}
static void cmd(u8 c){SAVE[0x5555]=0xAA;SAVE[0x2AAA]=0x55;SAVE[0x5555]=c;}
static void delay(int n){for(volatile int i=0;i<n;i++);}
int main(void){
  R16(0x04000204)=0x4317;
  R16(0x04000000)=0x0403;
  R16(0x04000084)=0x80;R16(0x04000080)=0x2277;R16(0x04000082)=2;R16(0x04000068)=0xF080;R16(0x0400006C)=0x8000|(2048-131072/440);
  cmd(0x90);delay(2000);u32 id=SAVE[0]|SAVE[1]<<8;cmd(0xF0);delay(2000);
  u32 count=0;if(SAVE[0]=='Z'&&SAVE[1]=='E')count=SAVE[2];
  text(4,4,"Z EMU GBA TEST",0x7FFF);
  int written=0;u32 frame=0;
  for(;;){wait();frame++;u32 k=~R16(0x04000130)&0x3FF;
    if((k&1)&&!written){written=1;cmd(0x80);cmd(0x30-0);SAVE[0x5555]=0xAA;
      cmd(0x80);SAVE[0x5555]=0xAA;SAVE[0x2AAA]=0x55;SAVE[0]=0x30;for(int i=0;i<200000&&SAVE[0]!=0xFF;i++);
      u8 d[3]={'Z','E',count+1};for(int i=0;i<3;i++){cmd(0xA0);SAVE[i]=d[i];delay(500);}}
    char a[]="frame 000000";num(a+6,frame,6);text(4,24,a,0x03FF);
    char b[]="flash id 00000";num(b+9,id,5);text(4,40,b,0x03FF);
    char c[]="starts saved 000 now 000";num(c+13,count,3);num(c+21,SAVE[2],3);text(4,56,c,0x03FF);
    char e[]="keys ..........";for(int i=0;i<10;i++)if(k>>i&1)e[5+i]="ABsSRLUDrl"[i];text(4,72,e,0x7C1F);
    for(int y=0;y<16;y++)for(int x=0;x<16;x++)VRAM[(100+y)*240+(frame*2+x)%240]=x<2?0:0x001F|(y*2<<10);
  }}
