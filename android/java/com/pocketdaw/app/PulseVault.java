package com.pocketdaw.app;

import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyPermanentlyInvalidatedException;
import android.security.keystore.KeyProperties;
import java.security.GeneralSecurityException;
import java.security.KeyStore;
import java.util.Arrays;
import javax.crypto.AEADBadTagException;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

/** AI 서비스의 키와 로그인 토큰을 잠근다 (네이티브 src/net/Vault.cpp). 여는 열쇠는 안드로이드 키스토어 안에만 있어서,
    앱의 파일을 통째로 베껴 가도 다른 기기에서는 열리지 않는다. */
public final class PulseVault
{
    private static final String STORE = "AndroidKeyStore", NAME = "pulse.accounts";
    private static final int NONCE = 12, TAG = 128;

    private static SecretKey key (boolean make) throws Exception
    {
        KeyStore store = KeyStore.getInstance (STORE);
        store.load (null);
        SecretKey known = (SecretKey) store.getKey (NAME, null);
        if (known != null || ! make)
            return known;
        KeyGenerator maker = KeyGenerator.getInstance (KeyProperties.KEY_ALGORITHM_AES, STORE);
        maker.init (new KeyGenParameterSpec.Builder (NAME, KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                        .setBlockModes (KeyProperties.BLOCK_MODE_GCM)
                        .setEncryptionPaddings (KeyProperties.ENCRYPTION_PADDING_NONE)
                        .setKeySize (256)
                        .build());
        return maker.generateKey();
    }

    /** 앞에 12바이트 번호, 뒤에 잠근 것. 안 되면 null */
    public static synchronized byte[] seal (byte[] plain)
    {
        for (int attempt = 0; attempt < 2; ++attempt)
        {
            try
            {
                Cipher c = Cipher.getInstance ("AES/GCM/NoPadding");
                c.init (Cipher.ENCRYPT_MODE, key (true));
                byte[] nonce = c.getIV(), locked = c.doFinal (plain);
                if (nonce.length != NONCE)
                    return null;
                byte[] out = Arrays.copyOf (nonce, NONCE + locked.length);
                System.arraycopy (locked, 0, out, NONCE, locked.length);
                return out;
            }
            catch (GeneralSecurityException e)
            {
                // 기기의 잠금을 바꾸면 열쇠가 못 쓰게 되기도 한다: 버리고 새로 만든다
                android.util.Log.i ("Pulse", "PulseVault: " + e.getClass().getSimpleName());
                forget();
            }
            catch (Exception e)
            {
                android.util.Log.i ("Pulse", "PulseVault: " + e.getClass().getSimpleName());
                return null;
            }
        }
        return null;
    }

    /** 열지 못하면 null (다른 기기에서 옮겨 온 파일, 못 쓰게 된 열쇠) */
    public static synchronized byte[] open (byte[] sealed)
    {
        if (sealed.length <= NONCE)
            return null;
        for (int attempt = 0; attempt < 3; ++attempt)
        {
            try
            {
                SecretKey k = key (false);
                if (k == null)
                    return null;
                Cipher c = Cipher.getInstance ("AES/GCM/NoPadding");
                c.init (Cipher.DECRYPT_MODE, k, new GCMParameterSpec (TAG, sealed, 0, NONCE));
                return c.doFinal (sealed, NONCE, sealed.length - NONCE);
            }
            catch (AEADBadTagException | KeyPermanentlyInvalidatedException e)
            {
                android.util.Log.i ("Pulse", "PulseVault: " + e.getClass().getSimpleName());
                return null;
            }
            catch (Exception e)
            {
                // 키스토어는 기기가 바쁘면 잠깐 답하지 않기도 한다: 여기서 포기하면 다음에 적을 때 앞의 키를 잃는다
                android.util.Log.i ("Pulse", "PulseVault: " + e.getClass().getSimpleName());
                android.os.SystemClock.sleep (200);
            }
        }
        return null;
    }

    private static void forget()
    {
        try
        {
            KeyStore store = KeyStore.getInstance (STORE);
            store.load (null);
            store.deleteEntry (NAME);
        }
        catch (Exception ignored) { }
    }
}
