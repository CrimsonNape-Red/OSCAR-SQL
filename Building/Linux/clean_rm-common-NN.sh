
# begin common script shell

# dpkg also runs this script when the package is upgraded or reinstalled, after the new
# version's files are in place: only clean up when the package is really being removed
case "$1" in
    remove|purge) ;;
    *) exit 0 ;;
esac

# delete all the folder not deleted by the purge command
#appli_name=$PROGNAME

echo "appli_name=${appli_name}"

list=$(find /usr/share -name ${appli_name} 2>/dev/null)

for folder in $list
do
   if [ $folder != '/usr/share/OSCAR' ]
   then
      echo "to delete : '$folder'"
      rm -r $folder
   fi
done

# end common script shell

