#include <jack/jack.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdlib.h>
/* jd NAME auto|<node prefix>  : stereo tone; auto = first two physical playback ports, as WineASIO does */
static jack_port_t*o[2],*in0;static double ph;
static int pr(jack_nframes_t n,void*a){float*l=jack_port_get_buffer(o[0],n),*r=jack_port_get_buffer(o[1],n);for(unsigned i=0;i<n;i++){l[i]=r[i]=.25*sin(ph);ph+=2*M_PI*440/48000;}return 0;}
int main(int c,char**v){jack_client_t*j=jack_client_open(v[1],JackNoStartServer,0);if(!j)return 1;o[0]=jack_port_register(j,"out_1",JACK_DEFAULT_AUDIO_TYPE,JackPortIsOutput,0);o[1]=jack_port_register(j,"out_2",JACK_DEFAULT_AUDIO_TYPE,JackPortIsOutput,0);
jack_set_process_callback(j,pr,0);jack_activate(j);char pat[200]="";if(strcmp(v[2],"auto"))snprintf(pat,200,"%s",v[2]);
const char**p=jack_get_ports(j,pat[0]?pat:0,JACK_DEFAULT_AUDIO_TYPE,JackPortIsInput);for(int i=0;p&&p[i]&&i<2;i++){printf("connect %s\n",p[i]);jack_connect(j,jack_port_name(o[i]),p[i]);}fflush(stdout);sleep(atoi(v[3]));return 0;}
