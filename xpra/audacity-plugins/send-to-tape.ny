$nyquist plug-in
$version 4
$type tool
$name "Send to Tape"
$author "Jacob Pereira"
$release 1.0.0
$copyright "GNU General Public License v2.0 or later"
$debugbutton false
$control CLIPNAME "Clip name" string "" "Audacity"
$control SOURCE "Audio" choice (("Selection" "Current selection") ("Project" "Whole project")) 0

(defun tape-send ()
  (let* ((start (get '*selection* 'start))
         (end (get '*selection* 'end))
         (tracks (get '*selection* 'tracks))
         (folder (strcat (get '*system-dir* 'home) "/.local/share/temporatape/audacity-send/"))
         (stamp (format nil "send-~a-~a-~a-~a-~a-~a" (nth 0 *system-time*)
                        (nth 1 *system-time*) (nth 2 *system-time*)
                        (nth 3 *system-time*) (nth 4 *system-time*) (random 100000000)))
         (wav (strcat folder stamp ".wav"))
         (request (strcat folder stamp ".request"))
         (name (if (> (length CLIPNAME) 0) CLIPNAME "Audacity")))
    (cond
      ((or (not (numberp start)) (not (numberp end))) "Open some audio first.")
      ((and (= SOURCE 0) (<= end start)) "Select the audio to send, or choose Whole project.")
      (t
       (when (= SOURCE 1) (aud-do "SelectAll:"))
       (let ((ok (cdr (aud-do (format nil "Export2: Filename=~s NumChannels=2" wav)))))
         (when (= SOURCE 1)
           (aud-do "SelectTracks: Track=0 TrackCount=0 Mode=Set")
           (dolist (track tracks)
             (aud-do (format nil "SelectTracks: Track=~a TrackCount=1 Mode=Add" (- track 1))))
           (aud-do (format nil "SelectTime: Start=~a End=~a" start end)))
         (if ok
             (let ((file (open request :direction :output)))
               (if file
                   (progn (format file "~a~%" name) (close file) "")
                   "Could not send to Tape: the handoff folder is unavailable."))
             "Audacity could not export the selected audio."))))))

(tape-send)
