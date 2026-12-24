package org.londonrecompiled.game;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.widget.TextView;
import java.io.*;
import java.security.MessageDigest;
import java.nio.file.Files;
import java.util.*;
import java.util.zip.*;

public class ImportActivity extends Activity {
    private TextView status;
    private File marker;
    private void launch(){
        startActivity(new Intent(this,org.libsdl.app.SDLActivity.class));
        finish();
    }
    @Override protected void onCreate(Bundle state){
        super.onCreate(state);
        marker=new File(getFilesDir(),"import-v1.ok");
        if(marker.isFile()){launch();return;}
        status=new TextView(this);
        status.setGravity(17);
        status.setTextSize(22);
        status.setText("LondonData.zip");
        setContentView(status);
        status.setOnClickListener(v->select());
        if(state==null)select();
    }
    private void select(){
        startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT)
            .addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"),1);
    }
    @Override protected void onActivityResult(int request,int result,Intent data){
        super.onActivityResult(request,result,data);
        if(request!=1 || result!=RESULT_OK || data==null)return;
        status.setClickable(false);
        new Thread(()->{
            try(InputStream raw=getContentResolver().openInputStream(data.getData());
                ZipInputStream zip=new ZipInputStream(new BufferedInputStream(raw));
                BufferedReader list=new BufferedReader(new InputStreamReader(getAssets().open("private.txt")))){
                Map<String,String[]> expected=new HashMap<>();
                String row;
                while((row=list.readLine())!=null){
                    String[] fields=row.split(" ");
                    expected.put(fields[0],fields);
                }
                byte[] buffer=new byte[131072];
                ZipEntry item;
                while((item=zip.getNextEntry())!=null){
                    String name=item.getName();
                    String[] match=expected.remove(name);
                    if(match==null)throw new IOException("LondonData.zip");
                    runOnUiThread(()->status.setText(name));
                    File out=new File(getFilesDir(),name.equals("original.iso")?"profile/disc.iso":"private-v1/"+name);
                    out.getParentFile().mkdirs();
                    File tmp=new File(out+".partial");
                    long remaining=Long.parseLong(match[1]);
                    MessageDigest hash=MessageDigest.getInstance("SHA-256");
                    try(OutputStream stream=new FileOutputStream(tmp)){
                        int n;
                        while((n=zip.read(buffer))!=-1){
                            if((remaining-=n)<0)throw new IOException(name);
                            hash.update(buffer,0,n);
                            stream.write(buffer,0,n);
                        }
                    }
                    String actual=String.format(Locale.ROOT,"%064x",new java.math.BigInteger(1,hash.digest()));
                    if(remaining!=0 || !actual.equalsIgnoreCase(match[2]))throw new IOException("SHA-256 "+name);
                    Files.move(tmp.toPath(),out.toPath(),java.nio.file.StandardCopyOption.REPLACE_EXISTING);
                }
                if(!expected.isEmpty())throw new IOException("LondonData.zip");
                marker.createNewFile();
                runOnUiThread(this::launch);
            }catch(Exception e){
                runOnUiThread(()->{status.setText("LondonData.zip\n"+e.getMessage());status.setClickable(true);});
            }
        }).start();
    }
}
