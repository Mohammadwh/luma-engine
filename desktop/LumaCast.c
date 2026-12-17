// A single authorized source. The main thread submits complete RGBA frames.
// PipeWire owns the transport buffers; never retain one between callbacks.
#include <pipewire/pipewire.h>
#include <spa/param/video/format-utils.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static struct pw_thread_loop *loop;
static struct pw_stream *stream;
static uint8_t *image;
static int width,height,bytes;
static int state;
static void changed(void *data,enum pw_stream_state old,enum pw_stream_state next,const char *error){
    state=next;
    if(error)fprintf(stderr,"Luma sharing: %s\n",error);
}
static void param(void *data,uint32_t id,const struct spa_pod *format){
    if(!format || id!=SPA_PARAM_Format)return;
    uint8_t mem[1024];
    struct spa_pod_builder b=SPA_POD_BUILDER_INIT(mem,sizeof mem);
    const struct spa_pod *p=spa_pod_builder_add_object(&b,SPA_TYPE_OBJECT_ParamBuffers,SPA_PARAM_Buffers,
        SPA_PARAM_BUFFERS_buffers,SPA_POD_CHOICE_RANGE_Int(4,2,12),
        SPA_PARAM_BUFFERS_blocks,SPA_POD_Int(1),
        SPA_PARAM_BUFFERS_size,SPA_POD_Int(bytes),
        SPA_PARAM_BUFFERS_stride,SPA_POD_Int(width*4));
    pw_stream_update_params(stream,&p,1);
}
static void process(void *data){
    struct pw_buffer *out=pw_stream_dequeue_buffer(stream);
    if(!out)return;
    struct spa_data *d=&out->buffer->datas[0];
    d->chunk->size=0;
    if(d->data && d->maxsize>=(uint32_t)bytes){
        memcpy(d->data,image,bytes);
        d->chunk->size=bytes;
        d->chunk->offset=0;
        d->chunk->stride=width*4;
    }
    pw_stream_queue_buffer(stream,out);
}
static const struct pw_stream_events events={PW_VERSION_STREAM_EVENTS,.state_changed=changed,.param_changed=param,.process=process};
void cast_close(void){
    if(loop){
        pw_thread_loop_stop(loop);
        if(stream)pw_stream_destroy(stream);
        pw_thread_loop_destroy(loop);
    }
    free(image); image=NULL;loop=NULL;stream=NULL;state=0;
}
int cast_open(int w,int h){
    if(loop||w<1||h<1||w>16384||h>16384||w*h>40000000)return -1;
    width=w;height=h;bytes=w*h*4;
    image=calloc(bytes,1);
    pw_init(NULL,NULL);
    loop=pw_thread_loop_new("luma-cast",NULL);
    if(!loop||!image)goto fail;
    stream=pw_stream_new_simple(pw_thread_loop_get_loop(loop),"Luma Screen Share",
        pw_properties_new(PW_KEY_MEDIA_CLASS,"Stream/Output/Video",PW_KEY_MEDIA_TYPE,"Video",
        PW_KEY_MEDIA_CATEGORY,"Capture",PW_KEY_MEDIA_ROLE,"Screen",PW_KEY_NODE_NAME,"luma.screencast",
        PW_KEY_NODE_DESCRIPTION,"Luma Screen Share",NULL),&events,NULL);
    if(!stream)goto fail;
    uint8_t mem[1024];
    struct spa_pod_builder b=SPA_POD_BUILDER_INIT(mem,sizeof mem);
    const struct spa_pod *p=spa_pod_builder_add_object(&b,SPA_TYPE_OBJECT_Format,SPA_PARAM_EnumFormat,
        SPA_FORMAT_mediaType,SPA_POD_Id(SPA_MEDIA_TYPE_video),
        SPA_FORMAT_mediaSubtype,SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw),
        SPA_FORMAT_VIDEO_format,SPA_POD_Id(SPA_VIDEO_FORMAT_RGBx),
        SPA_FORMAT_VIDEO_size,SPA_POD_Rectangle(&SPA_RECTANGLE(w,h)),
        SPA_FORMAT_VIDEO_framerate,SPA_POD_Fraction(&SPA_FRACTION(20,1)));
    if(pw_stream_connect(stream,PW_DIRECTION_OUTPUT,PW_ID_ANY,PW_STREAM_FLAG_DRIVER|PW_STREAM_FLAG_MAP_BUFFERS,&p,1)<0
       ||pw_thread_loop_start(loop)<0)goto fail;
    return 0;
fail:cast_close();return -1;
}
int cast_id(void){
    if(!loop)return -1;
    pw_thread_loop_lock(loop);
    int id=state<0?-1:state<PW_STREAM_STATE_PAUSED?0:(int)pw_stream_get_node_id(stream);
    pw_thread_loop_unlock(loop);
    return id;
}
int cast_frame(const char *pixels,int length){
    if(!stream||length!=bytes)return -1;
    pw_thread_loop_lock(loop);
    memcpy(image,pixels,bytes);
    int result=state<0?-1:state==PW_STREAM_STATE_STREAMING?pw_stream_trigger_process(stream):0;
    pw_thread_loop_unlock(loop);
    return result;
}
