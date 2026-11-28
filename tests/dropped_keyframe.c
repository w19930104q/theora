/********************************************************************
 *                                                                  *
 * THIS FILE IS PART OF THE OggTheora SOFTWARE CODEC SOURCE CODE.   *
 * USE, DISTRIBUTION AND REPRODUCTION OF THIS LIBRARY SOURCE IS     *
 * GOVERNED BY A BSD-STYLE SOURCE LICENSE INCLUDED WITH THIS SOURCE *
 * IN 'COPYING'. PLEASE READ THESE TERMS BEFORE DISTRIBUTING.       *
 *                                                                  *
 * THE Theora SOURCE CODE IS COPYRIGHT (C) 2002-2009,2025           *
 * by the Xiph.Org Foundation and contributors                      *
 * https://www.xiph.org/                                            *
 *                                                                  *
 ********************************************************************

  function: test dropped-keyframe recovery behaviour

 ********************************************************************/

#include <stdlib.h>
#include <string.h>
#include <theora/theora.h>
#include <theora/theoradec.h>
#include <theora/theoraenc.h>
#include "tests.h"

/*A minimal test buffer: a single 16x16 Y'CbCr plane filled with mid-gray.*/
static void fill_test_buffer(th_ycbcr_buffer _buf,
 int _w,int _h,unsigned char _val){
  (void)_w;
  memset(_buf[0].data,_val,_buf[0].stride*_h);
  memset(_buf[1].data,0x80,_buf[1].stride*(_h>>1));
  memset(_buf[2].data,0x80,_buf[2].stride*(_h>>1));
}

static int test_dropped_keyframe(void){
  th_info          info;
  th_enc_ctx      *enc;
  th_dec_ctx      *dec;
  th_setup_info   *setup;
  th_comment       comm;
  th_ycbcr_buffer  ycbcr;
  ogg_packet       op;
  ogg_int64_t      granpos;
  int              ret;
  int              flag;

  INFO("Initializing encoder info");
  th_info_init(&info);
  info.frame_width=16;
  info.frame_height=16;
  info.pic_width=16;
  info.pic_height=16;
  info.pic_x=0;
  info.pic_y=0;
  info.fps_numerator=1;
  info.fps_denominator=1;
  info.colorspace=TH_CS_UNSPECIFIED;
  info.pixel_fmt=TH_PF_420;
  info.target_bitrate=0;
  info.quality=32;
  info.keyframe_granule_shift=6;
  enc=th_encode_alloc(&info);
  if(enc==NULL)FAIL("th_encode_alloc failed");

  INFO("Collecting header packets");
  th_comment_init(&comm);
  setup=NULL;
  /*Feed the three header packets to the decoder setup.*/
  while((ret=th_encode_flushheader(enc,&comm,&op))>0){
    ret=th_decode_headerin(&info,&comm,&setup,&op);
    if(ret<=0)FAIL("Header decode failed");
  }
  th_comment_clear(&comm);
  if(setup==NULL)FAIL("No setup info from headers");

  INFO("Allocating decoder");
  dec=th_decode_alloc(&info,setup);
  if(dec==NULL)FAIL("th_decode_alloc failed");
  th_setup_free(setup);
  setup=NULL;

  /*Allocate test image buffers.*/
  {
    int yhstride=info.frame_width+2*16;
    int yheight=info.frame_height+2*16;
    int chstride=yhstride>>!(info.pixel_fmt&2);
    int cheight=yheight>>!(info.pixel_fmt&2);
    size_t yplane_sz=yhstride*(size_t)yheight+16;
    size_t cplane_sz=chstride*(size_t)cheight;
    unsigned char *buf=(unsigned char *)malloc(yplane_sz+2*cplane_sz);
    if(buf==NULL)FAIL("Buffer allocation failed");
    memset(buf,0x80,yplane_sz+2*cplane_sz);
    ycbcr[0].width=info.frame_width;
    ycbcr[0].height=info.frame_height;
    ycbcr[0].stride=yhstride;
    ycbcr[0].data=buf+16+yhstride*(ptrdiff_t)(yheight-16-1);
    ycbcr[1].width=info.frame_width>>!(info.pixel_fmt&2);
    ycbcr[1].height=info.frame_height>>!(info.pixel_fmt&2);
    ycbcr[1].stride=chstride;
    ycbcr[1].data=buf+yplane_sz+chstride*(ptrdiff_t)(cheight-16-1);
    ycbcr[2].width=ycbcr[1].width;
    ycbcr[2].height=ycbcr[1].height;
    ycbcr[2].stride=chstride;
    ycbcr[2].data=buf+yplane_sz+cplane_sz+chstride*(ptrdiff_t)(cheight-16-1);
  }

  /*Step 1: Encode and decode first keyframe (Intra).*/
  INFO("Encoding first keyframe");
  fill_test_buffer(ycbcr,info.frame_width,info.frame_height,0x40);
  ret=th_encode_ycbcr_in(enc,ycbcr);
  if(ret!=0)FAIL("th_encode_ycbcr_in failed");
  ret=th_encode_packetout(enc,1,&op);
  if(ret<=0)FAIL("First keyframe packetout failed");

  INFO("Decoding first keyframe");
  ret=th_decode_packetin(dec,&op,&granpos);
  if(ret!=0)FAIL("First keyframe decode should return 0 (success)");
  INFO("First keyframe decoded OK -- layer complete");

  /*Step 2: Signal that the next keyframe was dropped.*/
  INFO("Signalling dropped keyframe");
  flag=1;
  ret=th_decode_ctl(dec,TH_DECCTL_SET_DROPPED_KEYFRAME,&flag,sizeof(flag));
  if(ret!=0)FAIL("TH_DECCTL_SET_DROPPED_KEYFRAME should return 0");

  /*Step 3: Encode a delta (inter) frame and try to decode it.
    With dropped_keyframe=1, this should return TH_DUPFRAME.*/
  INFO("Encoding delta frame after dropped keyframe");
  fill_test_buffer(ycbcr,info.frame_width,info.frame_height,0x60);
  ret=th_encode_ycbcr_in(enc,ycbcr);
  if(ret!=0)FAIL("th_encode_ycbcr_in (delta) failed");
  ret=th_encode_packetout(enc,0,&op);
  if(ret<=0)FAIL("Delta packetout failed");

  INFO("Decoding delta after dropped keyframe (should fail)");
  ret=th_decode_packetin(dec,&op,&granpos);
  if(ret!=TH_DUPFRAME)FAIL("Delta after dropped keyframe should return TH_DUPFRAME");
  INFO("Delta correctly returned TH_DUPFRAME -- explicit failure confirmed");

  /*Step 4: Encode and decode a recovery keyframe.
    This should clear dropped_keyframe and produce a clean frame.*/
  INFO("Encoding recovery keyframe");
  fill_test_buffer(ycbcr,info.frame_width,info.frame_height,0x80);
  ret=th_encode_ycbcr_in(enc,ycbcr);
  if(ret!=0)FAIL("th_encode_ycbcr_in (recovery) failed");
  ret=th_encode_packetout(enc,1,&op);
  if(ret<=0)FAIL("Recovery keyframe packetout failed");

  INFO("Decoding recovery keyframe");
  ret=th_decode_packetin(dec,&op,&granpos);
  if(ret!=0)FAIL("Recovery keyframe decode should return 0 (success)");
  INFO("Recovery keyframe decoded OK -- first frame uses only its own state");

  /*Step 5: Verify that subsequent delta frames decode normally
    (dropped_keyframe was cleared by the recovery keyframe).*/
  INFO("Encoding normal delta frame after recovery");
  fill_test_buffer(ycbcr,info.frame_width,info.frame_height,0x90);
  ret=th_encode_ycbcr_in(enc,ycbcr);
  if(ret!=0)FAIL("th_encode_ycbcr_in (post-recovery delta) failed");
  ret=th_encode_packetout(enc,0,&op);
  if(ret<=0)FAIL("Post-recovery delta packetout failed");

  INFO("Decoding normal delta after recovery");
  ret=th_decode_packetin(dec,&op,&granpos);
  if(ret!=0)FAIL("Delta after recovery keyframe should decode normally");

  INFO("All tests passed");

  /*Cleanup.*/
  free(ycbcr[0].data-ycbcr[0].stride*(ptrdiff_t)(info.frame_height-1)-16);
  th_decode_free(dec);
  th_encode_free(enc);
  th_info_clear(&info);

  return 0;
}

int main(int argc,char *argv[]){
  (void)argc;
  (void)argv;
  return test_dropped_keyframe();
}
